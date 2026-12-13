// Decoupled Android audio subsystem replacing Google Oboe:
// - Producer thread renders 5 ms blocks via sound::Render into a lock-free SPSC ring buffer.
// - Consumer thread drives blocking AudioTrack (DirectByteBuffer JNI), blocking NDK AAudio, or OpenSL ES push.
// Removes real-time HAL callback mutex contention and prevents 0-callback AAudio startup stalls.

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_system.h>
#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>
#include <aaudio/AAudio.h>
#include <jni.h>
#include <pthread.h>
#include <sys/resource.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "audio/output.h"
#include "core/log.h"
#include "game/audio_diag.h"
#include "game/object_logger.h"

namespace audio {
namespace {

constexpr uint32_t kMixBlockFrames = 240;     // 5 ms per mixer render step
constexpr uint32_t kOutChunkFrames = 480;     // 10 ms per blocking output write
constexpr uint32_t kRingFrames = 8192;        // ~170.6 ms SPSC buffer capacity (power of two)
constexpr uint32_t kRingMask = kRingFrames - 1;
constexpr uint32_t kTargetFillFrames = 1920;  // 40 ms producer target fill
constexpr uint32_t kLowWaterFrames = 1440;    // 30 ms consumer wakeup threshold
constexpr uint32_t kAudioTrackBufFrames = 1440;
constexpr uint32_t kOpenSlNumBufs = 4;

static_assert((kRingFrames & kRingMask) == 0, "kRingFrames must be power of two");

enum class BackendKind : uint8_t {
    AudioTrack = 0,
    AAudio = 1,
    OpenSLES = 2,
};

enum class RunResult : uint8_t {
    Reopen = 0,
    Stopped = 1,
    Error = 2,
    Stalled = 3,
};

const char* BackendName(BackendKind kind) {
    switch (kind) {
        case BackendKind::AudioTrack: return "AudioTrack";
        case BackendKind::AAudio: return "AAudio";
        case BackendKind::OpenSLES: return "OpenSLES";
    }
    return "Unknown";
}

// Lock-free Single-Producer / Single-Consumer stereo-or-6ch float frame ring buffer.
class SpscFrameRing {
public:
    uint32_t AvailableRead() const {
        const uint64_t w = write_idx_.load(std::memory_order_acquire);
        const uint64_t r = read_idx_.load(std::memory_order_relaxed);
        return static_cast<uint32_t>(w - r);
    }

    uint32_t AvailableWrite() const {
        const uint64_t w = write_idx_.load(std::memory_order_relaxed);
        const uint64_t r = read_idx_.load(std::memory_order_acquire);
        return kRingFrames - static_cast<uint32_t>(w - r);
    }

    void Push(const float* src, uint32_t frames) {
        const uint64_t w = write_idx_.load(std::memory_order_relaxed);
        const uint32_t pos = static_cast<uint32_t>(w & kRingMask);
        const uint32_t first = std::min(frames, kRingFrames - pos);
        std::memcpy(storage_.data() + pos * kChannels, src, first * kChannels * sizeof(float));
        if (frames > first) {
            std::memcpy(storage_.data(), src + first * kChannels, (frames - first) * kChannels * sizeof(float));
        }
        write_idx_.store(w + frames, std::memory_order_release);
    }

    uint32_t Pop(float* dst, uint32_t frames) {
        const uint64_t w = write_idx_.load(std::memory_order_acquire);
        const uint64_t r = read_idx_.load(std::memory_order_relaxed);
        const uint32_t avail = static_cast<uint32_t>(w - r);
        const uint32_t count = std::min(frames, avail);
        if (count == 0) return 0;

        const uint32_t pos = static_cast<uint32_t>(r & kRingMask);
        const uint32_t first = std::min(count, kRingFrames - pos);
        std::memcpy(dst, storage_.data() + pos * kChannels, first * kChannels * sizeof(float));
        if (count > first) {
            std::memcpy(dst + first * kChannels, storage_.data(), (count - first) * kChannels * sizeof(float));
        }
        read_idx_.store(r + count, std::memory_order_release);
        return count;
    }

    // Consumer-side flush obeying SPSC ownership (only consumer updates read_idx_).
    void DiscardAll() {
        const uint64_t w = write_idx_.load(std::memory_order_acquire);
        read_idx_.store(w, std::memory_order_release);
    }

private:
    alignas(64) std::atomic<uint64_t> write_idx_{0};
    alignas(64) std::atomic<uint64_t> read_idx_{0};
    std::array<float, kRingFrames * kChannels> storage_{};
};

// Global audio subsystem state
SpscFrameRing g_ring;
std::function<void(float* out, uint32_t frames)> g_render;

std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<uint32_t> g_engine{kEngineAuto};
std::atomic<bool> g_surround_supported{false};
std::atomic<bool> g_surround_active{false};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_started{false};
std::atomic<bool> g_stop{false};
std::atomic<bool> g_reopen_requested{false};
std::atomic<bool> g_initial_open_done{false};
std::atomic<int> g_aaudio_stalls{0};
std::atomic<int> g_at_errors{0};

std::mutex g_mix_mu;
std::condition_variable g_mix_cv;
std::mutex g_state_mu;
std::condition_variable g_state_cv;
std::mutex g_ready_mu;
std::condition_variable g_ready_cv;

std::thread g_mix_thread;
std::thread g_out_thread;

struct ShutdownGuard {
    ~ShutdownGuard() {
        g_stop.store(true, std::memory_order_release);
        g_paused.store(false, std::memory_order_release);
        g_mix_cv.notify_all();
        g_state_cv.notify_all();
        if (g_mix_thread.joinable()) g_mix_thread.join();
        if (g_out_thread.joinable()) g_out_thread.join();
    }
} g_shutdown_guard;

// Cached JNI handles for AudioTrackOutput (initialized on app-ClassLoader thread)
struct JniHostState {
    std::mutex mu;
    JavaVM* vm = nullptr;
    jobject host_obj = nullptr;
    jclass host_cls = nullptr;
    jmethodID mid_open = nullptr;
    jmethodID mid_get_buf = nullptr;
    jmethodID mid_write = nullptr;
    jmethodID mid_set_paused = nullptr;
    jmethodID mid_close = nullptr;
    jmethodID mid_has_surround = nullptr;
    jobject direct_buf_ref = nullptr;
    int16_t* direct_pcm = nullptr;
    int32_t direct_cap_bytes = 0;
    bool ready = false;
} g_jni;

class ScopedJniEnv {
public:
    explicit ScopedJniEnv(JavaVM* vm) : vm_(vm) {
        if (!vm_) return;
        const jint rc = vm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6);
        if (rc == JNI_EDETACHED) {
            if (vm_->AttachCurrentThread(&env_, nullptr) == JNI_OK) {
                attached_ = true;
            } else {
                env_ = nullptr;
            }
        } else if (rc != JNI_OK) {
            env_ = nullptr;
        }
    }

    ~ScopedJniEnv() {
        if (attached_ && vm_) {
            vm_->DetachCurrentThread();
        }
    }

    JNIEnv* get() const { return env_; }

private:
    JavaVM* vm_ = nullptr;
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

void SetRealtimePriority(const char* name) {
    pthread_setname_np(pthread_self(), name);
    setpriority(PRIO_PROCESS, 0, -16);
}

inline float Sanitize(float x, uint32_t& nans) {
    if (!std::isfinite(x)) {
        ++nans;
        return 0.0f;
    }
    return x;
}

inline float SoftLimit(float x, uint32_t& clipped) {
    const float ax = std::fabs(x);
    if (ax <= 0.85f) return x;
    if (ax > 0.99f) ++clipped;
    const float over = ax - 0.85f;
    const float y = 0.85f + 0.14f * (over / (over + 0.14f));
    return std::copysign(y, x);
}

inline int16_t FloatToS16(float x) {
    const float clamped = std::clamp(x, -0.9999f, 0.9999f);
    return static_cast<int16_t>(std::lrintf(clamped * 32767.0f));
}

void RecordMixStats(const float* src6, uint32_t frames, bool mono) {
    constexpr float kMix3dB = 0.70710678f;
    constexpr float kLfeMix = 0.50f;
    float peak_l = 0.0f;
    float peak_r = 0.0f;
    uint32_t clipped = 0;
    uint32_t nans = 0;

    for (uint32_t i = 0; i < frames; ++i) {
        const float* f = src6 + i * kChannels;
        const float fl = Sanitize(f[FrontLeft], nans);
        const float fr = Sanitize(f[FrontRight], nans);
        const float c = Sanitize(f[Centre], nans);
        const float sub = Sanitize(f[Sub], nans);
        const float bl = Sanitize(f[BackLeft], nans);
        const float br = Sanitize(f[BackRight], nans);

        float l = fl + kMix3dB * (c + bl) + kLfeMix * sub;
        float r = fr + kMix3dB * (c + br) + kLfeMix * sub;
        if (mono) {
            const float m = 0.5f * (l + r);
            l = m;
            r = m;
        }
        peak_l = std::max(peak_l, std::fabs(l));
        peak_r = std::max(peak_r, std::fabs(r));
        if (std::fabs(l) > 0.99f) ++clipped;
        if (std::fabs(r) > 0.99f) ++clipped;
    }
    game::objlog::RecordAudioOutputStats(peak_l, peak_r, clipped, nans);
}

void FoldToPcm16(const float* src6, int16_t* dst, uint32_t frames, uint32_t out_channels, bool mono) {
    constexpr float kMix3dB = 0.70710678f;
    constexpr float kLfeMix = 0.50f;
    uint32_t dummy_clip = 0;
    uint32_t dummy_nan = 0;

    if (out_channels == kChannels) {
        for (uint32_t i = 0; i < frames * kChannels; ++i) {
            const float s = SoftLimit(Sanitize(src6[i], dummy_nan), dummy_clip);
            dst[i] = FloatToS16(s);
        }
        return;
    }

    for (uint32_t i = 0; i < frames; ++i) {
        const float* f = src6 + i * kChannels;
        const float fl = Sanitize(f[FrontLeft], dummy_nan);
        const float fr = Sanitize(f[FrontRight], dummy_nan);
        const float c = Sanitize(f[Centre], dummy_nan);
        const float sub = Sanitize(f[Sub], dummy_nan);
        const float bl = Sanitize(f[BackLeft], dummy_nan);
        const float br = Sanitize(f[BackRight], dummy_nan);

        float l = fl + kMix3dB * (c + bl) + kLfeMix * sub;
        float r = fr + kMix3dB * (c + br) + kLfeMix * sub;
        if (mono) {
            const float m = 0.5f * (l + r);
            l = m;
            r = m;
        }
        dst[i * 2] = FloatToS16(SoftLimit(l, dummy_clip));
        dst[i * 2 + 1] = FloatToS16(SoftLimit(r, dummy_clip));
    }
}

bool InitJniAudioHost() {
    std::lock_guard<std::mutex> lock(g_jni.mu);
    if (g_jni.ready) return true;

    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) {
        if (activity && env) env->DeleteLocalRef(activity);
        return false;
    }

    JavaVM* vm = nullptr;
    if (env->GetJavaVM(&vm) != JNI_OK || !vm) {
        env->DeleteLocalRef(activity);
        return false;
    }

    jclass act_cls = env->GetObjectClass(activity);
    jmethodID mid_get = env->GetMethodID(
        act_cls, "getAudioTrackOutput",
        "()Lio/github/mininxd/midnightclub3remixrecomp/AudioTrackOutput;");
    if (env->ExceptionCheck()) env->ExceptionClear();

    jobject host_local = mid_get ? env->CallObjectMethod(activity, mid_get) : nullptr;
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(act_cls);
    env->DeleteLocalRef(activity);
    if (!host_local) return false;

    jclass cls_local = env->GetObjectClass(host_local);
    jmethodID m_open = env->GetMethodID(cls_local, "open", "(III)Z");
    jmethodID m_buf = env->GetMethodID(cls_local, "getDirectBuffer", "()Ljava/nio/ByteBuffer;");
    jmethodID m_write = env->GetMethodID(cls_local, "writeBlocking", "(I)I");
    jmethodID m_pause = env->GetMethodID(cls_local, "setPaused", "(Z)V");
    jmethodID m_close = env->GetMethodID(cls_local, "close", "()V");
    jmethodID m_surr = env->GetMethodID(cls_local, "hasSurroundRoute", "()Z");
    if (env->ExceptionCheck()) env->ExceptionClear();

    if (!m_open || !m_buf || !m_write || !m_pause || !m_close || !m_surr) {
        env->DeleteLocalRef(cls_local);
        env->DeleteLocalRef(host_local);
        return false;
    }

    jobject buf_local = env->CallObjectMethod(host_local, m_buf);
    if (env->ExceptionCheck()) env->ExceptionClear();
    void* buf_ptr = buf_local ? env->GetDirectBufferAddress(buf_local) : nullptr;
    const jlong buf_cap = buf_local ? env->GetDirectBufferCapacity(buf_local) : 0;
    if (!buf_local || !buf_ptr || buf_cap < static_cast<jlong>(kOutChunkFrames * kChannels * 2)) {
        if (buf_local) env->DeleteLocalRef(buf_local);
        env->DeleteLocalRef(cls_local);
        env->DeleteLocalRef(host_local);
        return false;
    }

    g_jni.vm = vm;
    g_jni.host_obj = env->NewGlobalRef(host_local);
    g_jni.host_cls = static_cast<jclass>(env->NewGlobalRef(cls_local));
    g_jni.direct_buf_ref = env->NewGlobalRef(buf_local);
    g_jni.direct_pcm = static_cast<int16_t*>(buf_ptr);
    g_jni.direct_cap_bytes = static_cast<int32_t>(buf_cap);
    g_jni.mid_open = m_open;
    g_jni.mid_get_buf = m_buf;
    g_jni.mid_write = m_write;
    g_jni.mid_set_paused = m_pause;
    g_jni.mid_close = m_close;
    g_jni.mid_has_surround = m_surr;
    g_surround_supported.store(env->CallBooleanMethod(host_local, m_surr) != JNI_FALSE,
                               std::memory_order_relaxed);
    if (env->ExceptionCheck()) env->ExceptionClear();

    env->DeleteLocalRef(buf_local);
    env->DeleteLocalRef(cls_local);
    env->DeleteLocalRef(host_local);

    g_jni.ready = true;
    return true;
}

bool WantSurround(uint32_t mode) {
    if (mode == kOutputSurround) return true;
    if (mode == kOutputAuto) return g_surround_supported.load(std::memory_order_relaxed);
    return false;
}

void MarkInitialOpenComplete() {
    if (!g_initial_open_done.exchange(true, std::memory_order_acq_rel)) {
        std::lock_guard<std::mutex> lock(g_ready_mu);
        g_ready_cv.notify_all();
    }
}

void WaitWhilePaused(const std::function<void()>& on_pause, const std::function<void()>& on_resume) {
    on_pause();
    {
        std::unique_lock<std::mutex> lock(g_state_mu);
        g_state_cv.wait(lock, [] {
            return !g_paused.load(std::memory_order_acquire) ||
                   g_stop.load(std::memory_order_acquire) ||
                   g_reopen_requested.load(std::memory_order_acquire);
        });
    }
    if (!g_stop.load(std::memory_order_acquire) &&
        !g_reopen_requested.load(std::memory_order_acquire)) {
        g_ring.DiscardAll();
        on_resume();
    }
}

// Fill dst6 from ring buffer cleanly, padding underruns with silence and waking producer when low.
void PopChunkOrZero(float* dst6, uint32_t frames) {
    const uint32_t got = g_ring.Pop(dst6, frames);
    if (got < frames) {
        std::memset(dst6 + got * kChannels, 0, (frames - got) * kChannels * sizeof(float));
    }
    if (g_ring.AvailableRead() < kLowWaterFrames || got < frames) {
        g_mix_cv.notify_one();
    }
}

RunResult RunAudioTrack(uint32_t out_channels, bool& healthy_audio) {
    healthy_audio = false;
    if (!InitJniAudioHost()) return RunResult::Error;
    ScopedJniEnv jni(g_jni.vm);
    JNIEnv* env = jni.get();
    if (!env) return RunResult::Error;

    const jboolean opened = env->CallBooleanMethod(
        g_jni.host_obj, g_jni.mid_open, static_cast<jint>(kRate),
        static_cast<jint>(out_channels), static_cast<jint>(kAudioTrackBufFrames));
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (opened == JNI_FALSE) {
        return RunResult::Error;
    }

    // Re-sync direct buffer pointer if Java reallocated on format switch.
    jobject buf_local = env->CallObjectMethod(g_jni.host_obj, g_jni.mid_get_buf);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (buf_local) {
        void* ptr = env->GetDirectBufferAddress(buf_local);
        const jlong cap = env->GetDirectBufferCapacity(buf_local);
        if (ptr && cap >= static_cast<jlong>(kOutChunkFrames * out_channels * 2)) {
            if (g_jni.direct_buf_ref) env->DeleteGlobalRef(g_jni.direct_buf_ref);
            g_jni.direct_buf_ref = env->NewGlobalRef(buf_local);
            g_jni.direct_pcm = static_cast<int16_t*>(ptr);
            g_jni.direct_cap_bytes = static_cast<int32_t>(cap);
        }
        env->DeleteLocalRef(buf_local);
    }

    g_surround_active.store(out_channels == kChannels, std::memory_order_release);
    MarkInitialOpenComplete();
    LOGI("audio: active engine=AudioTrack ch=%u rate=%u (mode=%u, buf=%u)",
         out_channels, kRate, g_mode.load(std::memory_order_relaxed), kAudioTrackBufFrames);

    auto close_track = [&]() {
        env->CallVoidMethod(g_jni.host_obj, g_jni.mid_close);
        if (env->ExceptionCheck()) env->ExceptionClear();
    };

    // Wait briefly up to 30ms for mixer thread prefill before initial write.
    for (int wait_it = 0; wait_it < 15 && g_ring.AvailableRead() < kOutChunkFrames && !g_stop.load(); ++wait_it) {
        g_mix_cv.notify_one();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    float stage6[kOutChunkFrames * kChannels];
    const int32_t chunk_bytes = static_cast<int32_t>(kOutChunkFrames * out_channels * sizeof(int16_t));
    RunResult result = RunResult::Reopen;

    while (!g_stop.load(std::memory_order_acquire) &&
           !g_reopen_requested.load(std::memory_order_acquire)) {
        if (g_paused.load(std::memory_order_acquire)) {
            WaitWhilePaused(
                [&]() {
                    env->CallVoidMethod(g_jni.host_obj, g_jni.mid_set_paused, JNI_TRUE);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                },
                [&]() {
                    env->CallVoidMethod(g_jni.host_obj, g_jni.mid_set_paused, JNI_FALSE);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                });
            continue;
        }

        PopChunkOrZero(stage6, kOutChunkFrames);
        FoldToPcm16(stage6, g_jni.direct_pcm, kOutChunkFrames, out_channels, IsMono());

        const jint written = env->CallIntMethod(g_jni.host_obj, g_jni.mid_write, chunk_bytes);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            result = RunResult::Error;
            break;
        }
        if (written < 0) {
            LOGW("audio(AudioTrack): writeBlocking failed rc=%d, reopening", static_cast<int>(written));
            result = RunResult::Error;
            break;
        }
        if (written > 0) {
            healthy_audio = true;
            g_at_errors.store(0, std::memory_order_relaxed);
        }
    }

    close_track();
    return g_stop.load(std::memory_order_acquire) ? RunResult::Stopped : result;
}

AAudioStream* OpenAAudioStream(uint32_t out_channels, bool low_latency) {
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) return nullptr;

    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSampleRate(builder, static_cast<int32_t>(kRate));
    AAudioStreamBuilder_setChannelCount(builder, static_cast<int32_t>(out_channels));
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setPerformanceMode(
        builder, low_latency ? AAUDIO_PERFORMANCE_MODE_LOW_LATENCY : AAUDIO_PERFORMANCE_MODE_NONE);
    AAudioStreamBuilder_setUsage(builder, AAUDIO_USAGE_GAME);
    AAudioStreamBuilder_setContentType(builder, AAUDIO_CONTENT_TYPE_SONIFICATION);

    AAudioStream* stream = nullptr;
    const aaudio_result_t open_rc = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (open_rc != AAUDIO_OK || !stream) return nullptr;

    if (AAudioStream_getSampleRate(stream) != static_cast<int32_t>(kRate) ||
        AAudioStream_getChannelCount(stream) != static_cast<int32_t>(out_channels) ||
        AAudioStream_getFormat(stream) != AAUDIO_FORMAT_PCM_I16) {
        LOGW("audio(AAudio): unexpected stream params rate=%d ch=%d fmt=%d",
             AAudioStream_getSampleRate(stream), AAudioStream_getChannelCount(stream),
             AAudioStream_getFormat(stream));
        AAudioStream_close(stream);
        return nullptr;
    }

    const int32_t burst = std::max<int32_t>(AAudioStream_getFramesPerBurst(stream), 192);
    const int32_t target_buf = std::clamp(burst * 3, 960, 2880);
    AAudioStream_setBufferSizeInFrames(stream, target_buf);

    const aaudio_result_t start_rc = AAudioStream_requestStart(stream);
    if (start_rc != AAUDIO_OK) {
        LOGW("audio(AAudio): requestStart failed: %s", AAudio_convertResultToText(start_rc));
        AAudioStream_close(stream);
        return nullptr;
    }
    return stream;
}

RunResult RunAAudio(uint32_t out_channels, bool low_latency, bool& healthy_audio) {
    healthy_audio = false;
    AAudioStream* stream = OpenAAudioStream(out_channels, low_latency);
    if (!stream && low_latency) {
        stream = OpenAAudioStream(out_channels, false);
        low_latency = false;
    }
    if (!stream) return RunResult::Error;

    g_surround_active.store(out_channels == kChannels, std::memory_order_release);
    MarkInitialOpenComplete();
    LOGI("audio: active engine=AAudio-Blocking ch=%u rate=%u perf=%s buf=%d burst=%d",
         out_channels, kRate, low_latency ? "LowLatency" : "Standard",
         AAudioStream_getBufferSizeInFrames(stream), AAudioStream_getFramesPerBurst(stream));

    float stage6[kOutChunkFrames * kChannels];
    int16_t pcm[kOutChunkFrames * kChannels];
    int consec_zero = 0;
    uint32_t good_blocks = 0;
    bool keep_running = true;
    RunResult result = RunResult::Reopen;

    while (keep_running &&
           !g_stop.load(std::memory_order_acquire) &&
           !g_reopen_requested.load(std::memory_order_acquire)) {
        if (g_paused.load(std::memory_order_acquire)) {
            WaitWhilePaused(
                [&]() {
                    AAudioStream_requestPause(stream);
                    AAudioStream_requestFlush(stream);
                },
                [&]() {
                    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
                        g_reopen_requested.store(true, std::memory_order_release);
                    }
                });
            continue;
        }

        PopChunkOrZero(stage6, kOutChunkFrames);
        FoldToPcm16(stage6, pcm, kOutChunkFrames, out_channels, IsMono());

        uint32_t sent = 0;
        while (keep_running && sent < kOutChunkFrames &&
               !g_stop.load(std::memory_order_acquire) &&
               !g_paused.load(std::memory_order_acquire) &&
               !g_reopen_requested.load(std::memory_order_acquire)) {
            const aaudio_result_t rc = AAudioStream_write(
                stream, pcm + sent * out_channels,
                static_cast<int32_t>(kOutChunkFrames - sent), 150'000'000LL);
            if (rc < 0) {
                LOGW("audio(AAudio): write error %s", AAudio_convertResultToText(rc));
                result = (rc == AAUDIO_ERROR_TIMEOUT) ? RunResult::Stalled : RunResult::Error;
                keep_running = false;
                break;
            }
            if (rc == 0) {
                if (++consec_zero >= 3) {
                    LOGW("audio(AAudio): blocking write stalled after 450ms, switching tier");
                    result = RunResult::Stalled;
                    keep_running = false;
                    break;
                }
                continue;
            }
            consec_zero = 0;
            sent += static_cast<uint32_t>(rc);
        }
        if (keep_running && sent == kOutChunkFrames && ++good_blocks >= 50) {
            healthy_audio = true;
            g_aaudio_stalls.store(0, std::memory_order_relaxed);
        }
    }

    AAudioStream_requestStop(stream);
    AAudioStream_close(stream);
    return g_stop.load(std::memory_order_acquire) ? RunResult::Stopped : result;
}

struct OpenSlState {
    std::mutex mu;
    std::condition_variable cv;
    uint32_t free_slots = kOpenSlNumBufs;
    uint32_t write_slot = 0;
};

void SLAPIENTRY OpenSlCallback(SLAndroidSimpleBufferQueueItf, void* context) {
    auto* state = static_cast<OpenSlState*>(context);
    {
        std::lock_guard<std::mutex> lock(state->mu);
        if (state->free_slots < kOpenSlNumBufs) ++state->free_slots;
    }
    state->cv.notify_one();
}

RunResult RunOpenSL(uint32_t out_channels, bool& healthy_audio) {
    healthy_audio = false;
    SLObjectItf engine_obj = nullptr;
    SLEngineItf engine = nullptr;
    SLObjectItf mix_obj = nullptr;
    SLObjectItf player_obj = nullptr;
    SLPlayItf play = nullptr;
    SLAndroidSimpleBufferQueueItf bq = nullptr;

    auto cleanup = [&]() {
        if (player_obj) {
            if (play) (*play)->SetPlayState(play, SL_PLAYSTATE_STOPPED);
            (*player_obj)->Destroy(player_obj);
        }
        if (mix_obj) (*mix_obj)->Destroy(mix_obj);
        if (engine_obj) (*engine_obj)->Destroy(engine_obj);
    };

    if (slCreateEngine(&engine_obj, 0, nullptr, 0, nullptr, nullptr) != SL_RESULT_SUCCESS ||
        (*engine_obj)->Realize(engine_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS ||
        (*engine_obj)->GetInterface(engine_obj, SL_IID_ENGINE, &engine) != SL_RESULT_SUCCESS) {
        cleanup();
        return RunResult::Error;
    }
    if ((*engine)->CreateOutputMix(engine, &mix_obj, 0, nullptr, nullptr) != SL_RESULT_SUCCESS ||
        (*mix_obj)->Realize(mix_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS) {
        cleanup();
        return RunResult::Error;
    }

    SLDataLocator_AndroidSimpleBufferQueue loc_bq = {
        SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE, kOpenSlNumBufs};
    const SLuint32 sl_mask = (out_channels == 6)
        ? (SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT | SL_SPEAKER_FRONT_CENTER |
           SL_SPEAKER_LOW_FREQUENCY | SL_SPEAKER_BACK_LEFT | SL_SPEAKER_BACK_RIGHT)
        : (SL_SPEAKER_FRONT_LEFT | SL_SPEAKER_FRONT_RIGHT);
    SLDataFormat_PCM fmt = {
        SL_DATAFORMAT_PCM,
        out_channels,
        SL_SAMPLINGRATE_48,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        SL_PCMSAMPLEFORMAT_FIXED_16,
        sl_mask,
        SL_BYTEORDER_LITTLEENDIAN,
    };
    SLDataSource src = {&loc_bq, &fmt};
    SLDataLocator_OutputMix loc_mix = {SL_DATALOCATOR_OUTPUTMIX, mix_obj};
    SLDataSink sink = {&loc_mix, nullptr};

    const SLInterfaceID ids[1] = {SL_IID_ANDROIDSIMPLEBUFFERQUEUE};
    const SLboolean req[1] = {SL_BOOLEAN_TRUE};
    if ((*engine)->CreateAudioPlayer(engine, &player_obj, &src, &sink, 1, ids, req) != SL_RESULT_SUCCESS ||
        (*player_obj)->Realize(player_obj, SL_BOOLEAN_FALSE) != SL_RESULT_SUCCESS ||
        (*player_obj)->GetInterface(player_obj, SL_IID_PLAY, &play) != SL_RESULT_SUCCESS ||
        (*player_obj)->GetInterface(player_obj, SL_IID_ANDROIDSIMPLEBUFFERQUEUE, &bq) != SL_RESULT_SUCCESS) {
        cleanup();
        return RunResult::Error;
    }

    OpenSlState sl_state;
    if ((*bq)->RegisterCallback(bq, OpenSlCallback, &sl_state) != SL_RESULT_SUCCESS ||
        (*play)->SetPlayState(play, SL_PLAYSTATE_PLAYING) != SL_RESULT_SUCCESS) {
        cleanup();
        return RunResult::Error;
    }

    g_surround_active.store(out_channels == kChannels, std::memory_order_release);
    MarkInitialOpenComplete();
    LOGI("audio: active engine=OpenSLES ch=%u rate=%u bufs=%ux%u",
         out_channels, kRate, kOpenSlNumBufs, kOutChunkFrames);

    std::array<std::array<int16_t, kOutChunkFrames * kChannels>, kOpenSlNumBufs> slots{};
    float stage6[kOutChunkFrames * kChannels];
    const SLuint32 chunk_bytes = static_cast<SLuint32>(kOutChunkFrames * out_channels * sizeof(int16_t));
    RunResult result = RunResult::Reopen;
    uint32_t good_blocks = 0;

    while (!g_stop.load(std::memory_order_acquire) &&
           !g_reopen_requested.load(std::memory_order_acquire)) {
        if (g_paused.load(std::memory_order_acquire)) {
            WaitWhilePaused(
                [&]() {
                    (*play)->SetPlayState(play, SL_PLAYSTATE_PAUSED);
                    (*bq)->Clear(bq);
                    std::lock_guard<std::mutex> lock(sl_state.mu);
                    sl_state.free_slots = kOpenSlNumBufs;
                    sl_state.write_slot = 0;
                },
                [&]() {
                    (*play)->SetPlayState(play, SL_PLAYSTATE_PLAYING);
                });
            continue;
        }

        {
            std::unique_lock<std::mutex> lock(sl_state.mu);
            const bool ok = sl_state.cv.wait_for(lock, std::chrono::milliseconds(300), [&] {
                return sl_state.free_slots > 0 ||
                       g_stop.load(std::memory_order_acquire) ||
                       g_paused.load(std::memory_order_acquire) ||
                       g_reopen_requested.load(std::memory_order_acquire);
            });
            if (!ok) {
                LOGW("audio(OpenSLES): buffer queue stalled >300ms, reopening");
                result = RunResult::Stalled;
                break;
            }
            if (g_stop.load() || g_paused.load() || g_reopen_requested.load()) continue;
            --sl_state.free_slots;
        }

        PopChunkOrZero(stage6, kOutChunkFrames);
        int16_t* dst = slots[sl_state.write_slot].data();
        sl_state.write_slot = (sl_state.write_slot + 1u) % kOpenSlNumBufs;
        FoldToPcm16(stage6, dst, kOutChunkFrames, out_channels, IsMono());

        if ((*bq)->Enqueue(bq, dst, chunk_bytes) != SL_RESULT_SUCCESS) {
            result = RunResult::Error;
            break;
        }
        if (++good_blocks >= 50) healthy_audio = true;
    }

    cleanup();
    return g_stop.load(std::memory_order_acquire) ? RunResult::Stopped : result;
}

void MixerThreadMain() {
    SetRealtimePriority("mc3_aud_mix");
    float block[kMixBlockFrames * kChannels];

    while (!g_stop.load(std::memory_order_acquire)) {
        if (g_paused.load(std::memory_order_acquire)) {
            std::unique_lock<std::mutex> lock(g_mix_mu);
            g_mix_cv.wait(lock, [] {
                return !g_paused.load(std::memory_order_acquire) ||
                       g_stop.load(std::memory_order_acquire);
            });
            continue;
        }

        bool rendered_any = false;
        while (!g_stop.load(std::memory_order_acquire) &&
               !g_paused.load(std::memory_order_acquire) &&
               g_ring.AvailableRead() < kTargetFillFrames &&
               g_ring.AvailableWrite() >= kMixBlockFrames) {
            std::memset(block, 0, sizeof(block));
            if (g_render) {
                g_render(block, kMixBlockFrames);
            }
            RecordMixStats(block, kMixBlockFrames, IsMono());
            g_ring.Push(block, kMixBlockFrames);
            rendered_any = true;
        }

        if (!rendered_any) {
            std::unique_lock<std::mutex> lock(g_mix_mu);
            g_mix_cv.wait_for(lock, std::chrono::milliseconds(4), [] {
                return g_stop.load(std::memory_order_acquire) ||
                       (!g_paused.load(std::memory_order_acquire) &&
                        g_ring.AvailableRead() < kTargetFillFrames &&
                        g_ring.AvailableWrite() >= kMixBlockFrames);
            });
        }
    }
}

BackendKind PickBackend(uint32_t requested_engine, int attempt) {
    if (requested_engine == kEngineOpenSLES) {
        if (attempt == 0) return BackendKind::OpenSLES;
        return BackendKind::AudioTrack;
    }
    if (requested_engine == kEngineAAudio) {
        const int stalls = g_aaudio_stalls.load(std::memory_order_relaxed);
        if (stalls < 2 && attempt == 0) return BackendKind::AAudio;
        return (attempt % 2 == 0) ? BackendKind::AudioTrack : BackendKind::OpenSLES;
    }
    // kEngineAuto (0) and kEngineAudioTrack (3): Blocking DirectByteBuffer AudioTrack primary.
    const int at_errs = g_at_errors.load(std::memory_order_relaxed);
    if (requested_engine == kEngineAudioTrack && at_errs < 3) return BackendKind::AudioTrack;
    if (requested_engine == kEngineAuto && at_errs < 2 && attempt == 0) return BackendKind::AudioTrack;
    if (g_aaudio_stalls.load(std::memory_order_relaxed) < 2 && attempt <= 1) return BackendKind::AAudio;
    return (attempt % 2 == 0) ? BackendKind::OpenSLES : BackendKind::AudioTrack;
}

void OutputThreadMain() {
    SetRealtimePriority("mc3_aud_out");
    InitJniAudioHost();

    int fallback_attempt = 0;
    while (!g_stop.load(std::memory_order_acquire)) {
        if (g_paused.load(std::memory_order_acquire)) {
            MarkInitialOpenComplete();
            std::unique_lock<std::mutex> lock(g_state_mu);
            g_state_cv.wait(lock, [] {
                return !g_paused.load(std::memory_order_acquire) ||
                       g_stop.load(std::memory_order_acquire);
            });
            continue;
        }

        g_reopen_requested.store(false, std::memory_order_release);
        const uint32_t engine = g_engine.load(std::memory_order_acquire);
        const uint32_t mode = g_mode.load(std::memory_order_acquire);
        const uint32_t want_ch = WantSurround(mode) ? kChannels : 2u;
        const BackendKind backend = PickBackend(engine, fallback_attempt);

        bool healthy_audio = false;
        auto run_with_fallback_ch = [&](uint32_t ch) -> RunResult {
            switch (backend) {
                case BackendKind::AudioTrack: return RunAudioTrack(ch, healthy_audio);
                case BackendKind::AAudio: return RunAAudio(ch, engine == kEngineAAudio, healthy_audio);
                case BackendKind::OpenSLES: return RunOpenSL(ch, healthy_audio);
            }
            return RunResult::Error;
        };

        RunResult rc = run_with_fallback_ch(want_ch);
        if (rc == RunResult::Error && want_ch == kChannels) {
            LOGW("audio: 5.1 ch open failed on %s, falling back to stereo", BackendName(backend));
            rc = run_with_fallback_ch(2u);
        }

        if (rc == RunResult::Stopped || g_stop.load(std::memory_order_acquire)) break;
        if (healthy_audio) fallback_attempt = 0;

        if (rc == RunResult::Reopen) {
            fallback_attempt = 0;
            continue;
        }

        const bool is_stall = (rc == RunResult::Stalled);
        game::audio_diag::RecordOutputEvent(is_stall);
        if (backend == BackendKind::AAudio && is_stall) {
            g_aaudio_stalls.fetch_add(1, std::memory_order_relaxed);
        } else if (backend == BackendKind::AudioTrack) {
            g_at_errors.fetch_add(1, std::memory_order_relaxed);
        }
        ++fallback_attempt;
        LOGW("audio: %s %s, cycling backend (attempt=%d)",
             BackendName(backend), is_stall ? "stalled" : "errored", fallback_attempt);
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }

    MarkInitialOpenComplete();
}

}  // namespace

void StartOutput(std::function<void(float* out, uint32_t frames)> render) {
    if (g_started.exchange(true, std::memory_order_acq_rel)) return;

    g_render = std::move(render);
    g_stop.store(false, std::memory_order_release);
    g_initial_open_done.store(false, std::memory_order_release);

    InitJniAudioHost();
    g_surround_active.store(WantSurround(g_mode.load(std::memory_order_relaxed)),
                            std::memory_order_release);

    g_mix_thread = std::thread(MixerThreadMain);
    g_out_thread = std::thread(OutputThreadMain);

    std::unique_lock<std::mutex> lock(g_ready_mu);
    g_ready_cv.wait_for(lock, std::chrono::milliseconds(250), [] {
        return g_initial_open_done.load(std::memory_order_acquire);
    });
}

bool IsSurround() { return g_surround_active.load(std::memory_order_acquire); }

bool IsMono() { return g_mode.load(std::memory_order_relaxed) == kOutputMono; }

void SetOutputMode(uint32_t mode) {
    if (mode > kOutputMono) mode = kOutputAuto;
    const uint32_t prev = g_mode.exchange(mode, std::memory_order_acq_rel);
    if (prev == mode) return;
    LOGI("audio: output mode %u -> %u", prev, mode);

    const bool want_surround = WantSurround(mode);
    if (g_started.load(std::memory_order_acquire) &&
        want_surround != g_surround_active.load(std::memory_order_acquire)) {
        g_reopen_requested.store(true, std::memory_order_release);
        g_state_cv.notify_all();
    }
}

void SetAudioEngine(uint32_t engine) {
    if (engine > kEngineAudioTrack) engine = kEngineAuto;
    const uint32_t prev = g_engine.exchange(engine, std::memory_order_acq_rel);
    g_aaudio_stalls.store(0, std::memory_order_relaxed);
    g_at_errors.store(0, std::memory_order_relaxed);
    if (prev != engine && g_started.load(std::memory_order_acquire)) {
        LOGI("audio: engine changed %u -> %u, switching output", prev, engine);
        g_reopen_requested.store(true, std::memory_order_release);
        g_state_cv.notify_all();
    }
}

uint32_t GetAudioEngine() { return g_engine.load(std::memory_order_acquire); }

void SetPaused(bool paused) {
    const bool prev = g_paused.exchange(paused, std::memory_order_acq_rel);
    if (prev == paused) return;

    LOGI("audio: %s", paused ? "paused" : "resumed");
    g_mix_cv.notify_all();
    g_state_cv.notify_all();
}

void OnDeviceEvent(uint32_t event_type) {
    if (!g_started.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire)) return;
    if (event_type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        g_state_cv.notify_all();
    }
}

void HandleRouteChanged(bool surround, bool external) {
    g_surround_supported.store(surround, std::memory_order_release);
    if (!g_started.load(std::memory_order_acquire)) return;

    LOGI("audio: route changed surround=%d external=%d", surround ? 1 : 0, external ? 1 : 0);
    const uint32_t mode = g_mode.load(std::memory_order_acquire);
    const bool want_surround = WantSurround(mode);
    if (g_started.load(std::memory_order_acquire) &&
        want_surround != g_surround_active.load(std::memory_order_acquire)) {
        g_reopen_requested.store(true, std::memory_order_release);
        g_state_cv.notify_all();
    }
}

void Tick() {
    if (!g_started.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire)) return;
    if (g_reopen_requested.load(std::memory_order_acquire)) {
        g_state_cv.notify_all();
    }
}

}  // namespace audio

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSetAudioPaused(
    JNIEnv*, jclass, jboolean paused) {
    audio::SetPaused(paused != JNI_FALSE);
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeOnAudioRouteChanged(
    JNIEnv*, jclass, jboolean has_surround, jboolean has_external) {
    audio::HandleRouteChanged(has_surround != JNI_FALSE, has_external != JNI_FALSE);
}
