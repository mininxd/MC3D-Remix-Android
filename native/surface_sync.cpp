#include "surface_sync.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <dlfcn.h>
#include <mutex>
#include <sched.h>
#include <thread>

#ifdef __ANDROID__
#include <android/looper.h>
#include <android/native_window.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "core/log.h"

namespace surface_sync {

int64_t MonoNowNs() {
#ifdef CLOCK_MONOTONIC
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000ll + int64_t(ts.tv_nsec);
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
#endif
}

namespace {

#ifdef __ANDROID__
struct AChoreographer;
struct APerformanceHintManager;
struct APerformanceHintSession;

using FnSetFrameRateWithChangeStrategy = int32_t (*)(ANativeWindow*, float, int8_t, int8_t);
using FnSetFrameRate = int32_t (*)(ANativeWindow*, float, int8_t);
using FnChoreoGetInstance = AChoreographer* (*)();
using FnChoreoFrameCb64 = void (*)(int64_t, void*);
using FnChoreoFrameCb32 = void (*)(long, void*);
using FnChoreoPost64 = void (*)(AChoreographer*, FnChoreoFrameCb64, void*);
using FnChoreoPost32 = void (*)(AChoreographer*, FnChoreoFrameCb32, void*);
using FnAdpfGetManager = APerformanceHintManager* (*)();
using FnAdpfCreateSession = APerformanceHintSession* (*)(APerformanceHintManager*, const int32_t*, size_t, int64_t);
using FnAdpfUpdateTarget = int (*)(APerformanceHintSession*, int64_t);
using FnAdpfReportActual = int (*)(APerformanceHintSession*, int64_t);

constexpr int8_t kCompatDefault = 0;
constexpr int8_t kCompatFixedSource = 1;
constexpr int8_t kChangeOnlyIfSeamless = 0;

struct AndroidApis {
    FnSetFrameRateWithChangeStrategy set_frame_rate_strategy = nullptr;
    FnSetFrameRate set_frame_rate = nullptr;
    FnChoreoGetInstance choreo_get = nullptr;
    FnChoreoPost64 choreo_post64 = nullptr;
    FnChoreoPost32 choreo_post32 = nullptr;
    FnAdpfGetManager adpf_mgr = nullptr;
    FnAdpfCreateSession adpf_create = nullptr;
    FnAdpfUpdateTarget adpf_update_target = nullptr;
    FnAdpfReportActual adpf_report_actual = nullptr;
};

const AndroidApis& Apis() {
    static const AndroidApis api = [] {
        AndroidApis a;
        void* lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if (!lib) lib = RTLD_DEFAULT;
        a.set_frame_rate_strategy =
            reinterpret_cast<FnSetFrameRateWithChangeStrategy>(dlsym(lib, "ANativeWindow_setFrameRateWithChangeStrategy"));
        a.set_frame_rate = reinterpret_cast<FnSetFrameRate>(dlsym(lib, "ANativeWindow_setFrameRate"));
        a.choreo_get = reinterpret_cast<FnChoreoGetInstance>(dlsym(lib, "AChoreographer_getInstance"));
        a.choreo_post64 = reinterpret_cast<FnChoreoPost64>(dlsym(lib, "AChoreographer_postFrameCallback64"));
        a.choreo_post32 = reinterpret_cast<FnChoreoPost32>(dlsym(lib, "AChoreographer_postFrameCallback"));
        a.adpf_mgr = reinterpret_cast<FnAdpfGetManager>(dlsym(lib, "APerformanceHint_getManager"));
        a.adpf_create = reinterpret_cast<FnAdpfCreateSession>(dlsym(lib, "APerformanceHint_createSession"));
        a.adpf_update_target =
            reinterpret_cast<FnAdpfUpdateTarget>(dlsym(lib, "APerformanceHint_updateTargetWorkDuration"));
        a.adpf_report_actual =
            reinterpret_cast<FnAdpfReportActual>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
        return a;
    }();
    return api;
}
#endif

std::atomic<int64_t> g_choreo_vsync_ns{0};
std::atomic<int64_t> g_choreo_period_ns{0};
std::atomic<int64_t> g_timing_vsync_ns{0};
std::atomic<int64_t> g_timing_period_ns{0};

std::atomic<bool> g_foreground{true};
std::atomic<bool> g_need_choreo{false};

#ifdef __ANDROID__
std::mutex g_looper_mu;
ALooper* g_looper = nullptr;
std::once_flag g_choreo_once;
AChoreographer* g_choreo = nullptr;
std::atomic<bool> g_choreo_armed{false};

void OnChoreoTick(int64_t frame_time_ns);

void OnChoreoCb64(int64_t frame_time_ns, void*) { OnChoreoTick(frame_time_ns); }
void OnChoreoCb32(long frame_time_ns, void*) { OnChoreoTick(int64_t(frame_time_ns)); }

void PostNextChoreo() {
    if (!g_choreo) return;
    const auto& api = Apis();
    if (api.choreo_post64) {
        api.choreo_post64(g_choreo, OnChoreoCb64, nullptr);
    } else if (api.choreo_post32) {
        api.choreo_post32(g_choreo, OnChoreoCb32, nullptr);
    }
}

void OnChoreoTick(int64_t frame_time_ns) {
    const int64_t prev = g_choreo_vsync_ns.exchange(frame_time_ns, std::memory_order_release);
    if (prev > 0) {
        const int64_t delta = frame_time_ns - prev;
        if (delta >= 3'500'000ll && delta <= 40'000'000ll) {
            const int64_t cur = g_choreo_period_ns.load(std::memory_order_relaxed);
            int64_t next_p = delta;
            if (cur > 0 && std::abs(delta - cur) < 600'000ll) {
                next_p = (cur * 7 + delta) / 8;
            }
            g_choreo_period_ns.store(next_p, std::memory_order_release);
        }
    }
    if (g_foreground.load(std::memory_order_acquire) && g_need_choreo.load(std::memory_order_acquire)) {
        PostNextChoreo();
    } else {
        g_choreo_armed.store(false, std::memory_order_release);
    }
}

void EnsureChoreographerStarted() {
    std::call_once(g_choreo_once, [] {
        const auto& api = Apis();
        if (!api.choreo_get || (!api.choreo_post64 && !api.choreo_post32)) return;
        std::thread([] {
            pthread_setname_np(pthread_self(), "choreo");
            ALooper* lp = ALooper_prepare(0);
            if (!lp) return;
            ALooper_acquire(lp);
            {
                std::lock_guard lock(g_looper_mu);
                g_looper = lp;
            }
            g_choreo = Apis().choreo_get();
            for (;;) {
                if (g_choreo && g_foreground.load(std::memory_order_acquire) &&
                    g_need_choreo.load(std::memory_order_acquire) &&
                    !g_choreo_armed.exchange(true, std::memory_order_acq_rel)) {
                    PostNextChoreo();
                }
                ALooper_pollOnce(g_foreground.load(std::memory_order_acquire) ? 250 : 1000, nullptr, nullptr, nullptr);
            }
        }).detach();
    });
}
#endif

bool BestVsyncClock(int64_t now_ns, int64_t& out_vsync_ns, int64_t& out_period_ns) {
    const int64_t t_p = g_timing_period_ns.load(std::memory_order_acquire);
    const int64_t t_v = g_timing_vsync_ns.load(std::memory_order_acquire);
    if (t_p >= 3'500'000ll && t_p <= 40'000'000ll && t_v > 0 && (now_ns - t_v) < 500'000'000ll) {
        out_vsync_ns = t_v;
        out_period_ns = t_p;
        return true;
    }
    const int64_t c_p = g_choreo_period_ns.load(std::memory_order_acquire);
    const int64_t c_v = g_choreo_vsync_ns.load(std::memory_order_acquire);
    if (c_p >= 3'500'000ll && c_p <= 40'000'000ll && c_v > 0 && (now_ns - c_v) < 500'000'000ll) {
        out_vsync_ns = c_v;
        out_period_ns = c_p;
        return true;
    }
    return false;
}

bool FindVsyncDivisor(int64_t hw_period_ns, uint64_t target_period_ns, int64_t& out_snap_period_ns) {
    if (hw_period_ns <= 0 || target_period_ns == 0) return false;
    const int64_t k = std::max<int64_t>(1ll, int64_t(std::llround(double(target_period_ns) / double(hw_period_ns))));
    const int64_t cand = k * hw_period_ns;
    const double err = std::abs(double(cand) - double(target_period_ns)) / double(target_period_ns);
    if (err < 0.08) {
        out_snap_period_ns = cand;
        return true;
    }
    return false;
}

int64_t NearestVsyncPhase(int64_t ref_vsync_ns, int64_t step_ns, int64_t target_ns, int64_t phase_offset_ns) {
    const int64_t base = ref_vsync_ns + phase_offset_ns;
    const double d = double(target_ns - base) / double(step_ns);
    return base + int64_t(std::llround(d)) * step_ns;
}

std::mutex g_rate_mu;
void* g_last_rate_win = nullptr;
float g_last_rate_hz = -1.0f;
bool g_last_rate_fixed = false;

std::mutex g_adpf_mu;
std::atomic<int32_t> g_game_tid{0};
std::atomic<int32_t> g_render_tid{0};
#ifdef __ANDROID__
APerformanceHintSession* g_adpf_session = nullptr;
int64_t g_adpf_target_ns = 0;
bool g_adpf_attempted = false;
#endif
thread_local int64_t tl_work_start_ns = 0;

}  // namespace

void OnForeground(bool on) {
    g_foreground.store(on, std::memory_order_release);
#ifdef __ANDROID__
    if (on) {
        std::lock_guard lock(g_looper_mu);
        if (g_looper) ALooper_wake(g_looper);
    }
#endif
}

void NotifyWindow(void* anw, float want_hz, bool fixed_source) {
#ifdef __ANDROID__
    if (!anw || want_hz <= 1.0f) return;
    std::lock_guard lock(g_rate_mu);
    if (anw == g_last_rate_win && std::fabs(want_hz - g_last_rate_hz) < 0.1f && fixed_source == g_last_rate_fixed) {
        return;
    }
    const auto& api = Apis();
    const int8_t compat = fixed_source ? kCompatFixedSource : kCompatDefault;
    int32_t rc = -1;
    if (api.set_frame_rate_strategy) {
        rc = api.set_frame_rate_strategy(static_cast<ANativeWindow*>(anw), want_hz, compat, kChangeOnlyIfSeamless);
    } else if (api.set_frame_rate) {
        rc = api.set_frame_rate(static_cast<ANativeWindow*>(anw), want_hz, compat);
    }
    g_last_rate_win = anw;
    g_last_rate_hz = want_hz;
    g_last_rate_fixed = fixed_source;
    if (rc == 0) {
        LOGI("[OK] surface: setFrameRate %.1f Hz (compat=%d)", want_hz, int(compat));
    }
#else
    (void)anw;
    (void)want_hz;
    (void)fixed_source;
#endif
}

void ReportPresentTiming(uint64_t actual_present_ns, uint64_t refresh_period_ns) {
    if (refresh_period_ns >= 3'500'000ull && refresh_period_ns <= 40'000'000ull) {
        g_timing_period_ns.store(int64_t(refresh_period_ns), std::memory_order_release);
    }
    if (actual_present_ns > 0) {
        g_timing_vsync_ns.store(int64_t(actual_present_ns), std::memory_order_release);
    }
}

uint64_t MeasuredRefreshPeriodNs() {
    const int64_t t_p = g_timing_period_ns.load(std::memory_order_acquire);
    const int64_t t_v = g_timing_vsync_ns.load(std::memory_order_acquire);
    const int64_t now = MonoNowNs();
    if (t_p >= 3'500'000ll && t_p <= 40'000'000ll && t_v > 0 && (now - t_v) < 1'000'000'000ll) {
        return uint64_t(t_p);
    }
    const int64_t c_p = g_choreo_period_ns.load(std::memory_order_acquire);
    const int64_t c_v = g_choreo_vsync_ns.load(std::memory_order_acquire);
    if (c_p >= 3'500'000ll && c_p <= 40'000'000ll && c_v > 0 && (now - c_v) < 1'000'000'000ll) {
        return uint64_t(c_p);
    }
    return 0;
}

float MeasuredRefreshHz() {
    const uint64_t p = MeasuredRefreshPeriodNs();
    if (p == 0) return 0.0f;
    return float(1000000000.0 / double(p));
}

uint64_t NextAlignedPresentNs(int64_t now_ns, uint64_t target_period_ns, int64_t& io_last_desired_ns) {
    if (target_period_ns == 0) {
        io_last_desired_ns = 0;
        return 0;
    }
    int64_t step_ns = int64_t(target_period_ns);
    int64_t vsync_ns = 0;
    int64_t hw_period_ns = 0;
    const bool have_vsync = BestVsyncClock(now_ns, vsync_ns, hw_period_ns);
    if (have_vsync) {
        int64_t snapped = step_ns;
        if (FindVsyncDivisor(hw_period_ns, target_period_ns, snapped)) {
            step_ns = snapped;
        }
    }

    int64_t candidate = (io_last_desired_ns > 0) ? (io_last_desired_ns + step_ns) : (now_ns + step_ns / 2);
    if (have_vsync && step_ns >= hw_period_ns) {
        const int64_t aligned = NearestVsyncPhase(vsync_ns, step_ns, candidate, 0);
        if (std::abs(aligned - candidate) <= step_ns / 2) {
            candidate = aligned;
        }
    }
    // Never hold back a frame whose slot is already at/behind now (avoids stalling slower GPUs).
    if (candidate <= now_ns + 1'500'000ll) {
        io_last_desired_ns = now_ns;
        return 0;
    }
    if (candidate > now_ns + 50'000'000ll) {
        candidate = now_ns + step_ns;
    }
    io_last_desired_ns = candidate;
    return uint64_t(candidate);
}

void PaceTarget(uint32_t cap) {
    static int64_t next_ns = 0;
    int64_t now_ns = MonoNowNs();
    if (!cap) {
        g_need_choreo.store(false, std::memory_order_release);
        next_ns = now_ns;
        return;
    }

    g_need_choreo.store(true, std::memory_order_release);
#ifdef __ANDROID__
    EnsureChoreographerStarted();
    {
        std::lock_guard lock(g_looper_mu);
        if (g_looper && !g_choreo_armed.load(std::memory_order_acquire)) {
            ALooper_wake(g_looper);
        }
    }
#endif

    const uint64_t base_period_ns = 1000000000ull / cap;
    int64_t step_ns = int64_t(base_period_ns);
    int64_t vsync_ns = 0;
    int64_t hw_period_ns = 0;
    const bool have_vsync = BestVsyncClock(now_ns, vsync_ns, hw_period_ns);
    bool phase_locked = false;
    int64_t phase_offset_ns = 0;
    if (have_vsync) {
        int64_t snapped = step_ns;
        if (FindVsyncDivisor(hw_period_ns, base_period_ns, snapped)) {
            step_ns = snapped;
            phase_locked = true;
            // Wake right after the hardware VSync tick (~1 ms) so CPU+GPU run inside the fresh interval.
            phase_offset_ns = std::min<int64_t>(1'200'000ll, hw_period_ns / 8);
        }
    }

    if (next_ns == 0) next_ns = now_ns;
    next_ns += step_ns;
    if (next_ns < now_ns - step_ns) next_ns = now_ns;

    if (phase_locked) {
        const int64_t ideal = NearestVsyncPhase(vsync_ns, step_ns, next_ns, phase_offset_ns);
        const int64_t err = ideal - next_ns;
        if (std::abs(err) > 1'500'000ll && std::abs(err) < step_ns / 2) {
            next_ns += err / 4;
        }
    }

    if (now_ns >= next_ns) return;

    constexpr int64_t kSpinWindowNs = 250'000ll;
    if (now_ns + kSpinWindowNs < next_ns) {
        const int64_t sleep_to = next_ns - kSpinWindowNs;
#ifdef CLOCK_MONOTONIC
        struct timespec req {};
        req.tv_sec = sleep_to / 1000000000ll;
        req.tv_nsec = sleep_to % 1000000000ll;
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &req, nullptr);
#else
        std::this_thread::sleep_for(std::chrono::nanoseconds(sleep_to - now_ns));
#endif
    }
    while (MonoNowNs() < next_ns) {
        sched_yield();
    }
}

void RegisterGameThread() {
#ifdef __ANDROID__
    if (g_game_tid.load(std::memory_order_relaxed) != 0) return;
    setpriority(PRIO_PROCESS, 0, -4);
    g_game_tid.store(int32_t(syscall(SYS_gettid)), std::memory_order_release);
#endif
}

void RegisterRenderThread() {
#ifdef __ANDROID__
    if (g_render_tid.load(std::memory_order_relaxed) != 0) return;
    g_render_tid.store(int32_t(syscall(SYS_gettid)), std::memory_order_release);
#endif
}

void BeginWorkFrame() {
    tl_work_start_ns = MonoNowNs();
}

void EndWorkFrame(uint32_t target_fps) {
#ifdef __ANDROID__
    const int64_t start = tl_work_start_ns;
    const int64_t now = MonoNowNs();
    tl_work_start_ns = now;
    if (start <= 0 || now <= start) return;

    const auto& api = Apis();
    if (!api.adpf_mgr || !api.adpf_create || !api.adpf_report_actual) return;

    const uint32_t fps = target_fps >= 30u ? target_fps : 60u;
    const int64_t target_ns = int64_t(1000000000ull / fps);

    std::lock_guard lock(g_adpf_mu);
    if (!g_adpf_session && !g_adpf_attempted) {
        const int32_t gtid = g_game_tid.load(std::memory_order_acquire);
        const int32_t rtid = g_render_tid.load(std::memory_order_acquire);
        if (gtid > 0 && rtid > 0) {
            g_adpf_attempted = true;
            if (APerformanceHintManager* mgr = api.adpf_mgr()) {
                const int32_t tids[2] = {gtid, rtid};
                g_adpf_session = api.adpf_create(mgr, tids, 2u, target_ns);
                g_adpf_target_ns = target_ns;
                if (g_adpf_session) {
                    LOGI("[OK] surface: ADPF PerformanceHint session active (target=%.1fms)",
                         double(target_ns) / 1e6);
                }
            }
        }
    }
    if (!g_adpf_session) return;
    if (api.adpf_update_target && target_ns != g_adpf_target_ns) {
        api.adpf_update_target(g_adpf_session, target_ns);
        g_adpf_target_ns = target_ns;
    }
    const int64_t work_ns = std::clamp<int64_t>(now - start, 500'000ll, 100'000'000ll);
    api.adpf_report_actual(g_adpf_session, work_ns);
#else
    (void)target_fps;
#endif
}

}  // namespace surface_sync
