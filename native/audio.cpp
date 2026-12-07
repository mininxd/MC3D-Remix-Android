// mixer output through an SDL audio stream (AAudio underneath): the 5.1 mix folded to the stereo pair Android plays
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>
#if defined(__ANDROID__) || defined(__linux__)
#include <sys/resource.h>
#endif

#include "audio/output.h"
#include "core/log.h"
#include "game/object_logger.h"

namespace audio {

namespace {

constexpr float kCentreFold = 0.707f;
constexpr uint32_t kBlock = kRate / 200;  // 5ms (240 frames) for low-latency Android bursts
constexpr int64_t kStallThresholdMs = 1200;
constexpr int64_t kReopenCooldownMs = 1500;

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_started{false};
std::atomic<bool> g_stream_open{false};
std::atomic<bool> g_reopen_requested{false};
std::atomic<int64_t> g_last_feed_ms{0};
std::atomic<int64_t> g_unpaused_ms{0};
std::atomic<int64_t> g_last_reopen_ms{0};

std::mutex g_stream_mu;
std::function<void(float*, uint32_t)> g_render;
SDL_AudioStream* g_stream = nullptr;

struct Pump {
    Pump(std::function<void(float*, uint32_t)> fn, bool s16) : render(std::move(fn)), use_s16(s16) {}
    std::function<void(float*, uint32_t)> render;
    bool use_s16 = false;
    std::vector<float> mix = std::vector<float>(kBlock * kChannels);
    std::vector<float> out_f32;
    std::vector<int16_t> out_s16;
};

std::unique_ptr<Pump> g_pump;

// Fast C1-continuous soft-knee limiter (no libm tanh overhead) so multi-voice gameplay mixes
// (radio + engine + SFX + reverb) never hard-clip or distort on Android AAudio output.
float SoftLimit(float x, uint32_t& clipped, uint32_t& nans) {
    if (!std::isfinite(x)) {
        ++nans;
        return 0.0f;
    }
    constexpr float kKnee = 0.80f;
    constexpr float kHead = 0.18f;  // compresses [0.80 .. inf) smoothly into [0.80 .. 0.98)
    const float ax = std::fabs(x);
    if (ax <= kKnee) return x;
    if (ax > 1.0f) ++clipped;
    const float u = (ax - kKnee) / kHead;
    const float shaped = kKnee + kHead * (u / (1.0f + u));
    return std::copysign(std::min(shaped, 0.995f), x);
}

// L = FL + kCentreFold C + BL and R = FR + kCentreFold C + BR without the sub; mono hears the average of the two
void FoldChunk(const float* in, uint32_t frames, bool mono, bool use_s16,
               std::vector<float>& out_f32, std::vector<int16_t>& out_s16) {
    float peak_l = 0.0f;
    float peak_r = 0.0f;
    uint32_t clipped = 0u;
    uint32_t nans = 0u;
    constexpr float kFoldHeadroom = 0.45f;
    for (uint32_t i = 0; i < frames; i++) {
        const float* f = in + size_t(i) * kChannels;
        float c = f[Centre] * kCentreFold;
        float l = (f[FrontLeft] + c + f[BackLeft]) * kFoldHeadroom;
        float r = (f[FrontRight] + c + f[BackRight]) * kFoldHeadroom;
        if (mono) l = r = (l + r) * 0.5f;
        if (std::isfinite(l)) peak_l = std::max(peak_l, std::fabs(l));
        if (std::isfinite(r)) peak_r = std::max(peak_r, std::fabs(r));
        const float sl = SoftLimit(l, clipped, nans);
        const float sr = SoftLimit(r, clipped, nans);
        if (use_s16) {
            out_s16.push_back(static_cast<int16_t>(std::lround(std::clamp(sl, -1.0f, 1.0f) * 32767.0f)));
            out_s16.push_back(static_cast<int16_t>(std::lround(std::clamp(sr, -1.0f, 1.0f) * 32767.0f)));
        } else {
            out_f32.push_back(sl);
            out_f32.push_back(sr);
        }
    }
    game::objlog::RecordAudioOutputStats(peak_l, peak_r, clipped, nans);
}

void SDLCALL Feed(void* user, SDL_AudioStream* stream, int additional, int) {
#if defined(__ANDROID__) || defined(__linux__)
    static thread_local bool s_prio_set = false;
    if (!s_prio_set) {
        ::setpriority(PRIO_PROCESS, 0, -16);
        s_prio_set = true;
    }
#endif
    g_last_feed_ms.store(NowMs(), std::memory_order_relaxed);
    auto& p = *static_cast<Pump*>(user);
    const int frame_bytes = p.use_s16 ? int(2 * sizeof(int16_t)) : int(2 * sizeof(float));
    if (additional <= 0) return;
    const uint32_t want_frames = static_cast<uint32_t>(additional / frame_bytes);
    if (want_frames == 0u) return;

    // Render exact requested frames directly in <=kBlock (5ms) sub-blocks with zero staging lag.
    if (p.use_s16) {
        p.out_s16.clear();
        p.out_s16.reserve(size_t(want_frames) * 2u);
    } else {
        p.out_f32.clear();
        p.out_f32.reserve(size_t(want_frames) * 2u);
    }

    const bool mono = (g_mode.load(std::memory_order_relaxed) == kOutputMono);
    uint32_t left = want_frames;
    while (left > 0u) {
        const uint32_t chunk = std::min(left, kBlock);
        p.render(p.mix.data(), chunk);
        FoldChunk(p.mix.data(), chunk, mono, p.use_s16, p.out_f32, p.out_s16);
        left -= chunk;
    }

    if (p.use_s16) {
        SDL_PutAudioStreamData(stream, p.out_s16.data(), int(p.out_s16.size() * sizeof(int16_t)));
    } else {
        SDL_PutAudioStreamData(stream, p.out_f32.data(), int(p.out_f32.size() * sizeof(float)));
    }
}

bool OpenStreamLocked(const char* reason) {
    if (!g_render) return false;
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        LOGE("audio: SDL audio unavailable (%s): %s", reason, SDL_GetError());
        return false;
    }

    // Destroy old SDL stream BEFORE replacing g_pump so no callback can touch a freed Pump.
    g_stream_open.store(false, std::memory_order_release);
    if (g_stream) {
        SDL_DestroyAudioStream(g_stream);
        g_stream = nullptr;
    }
    g_pump.reset();

    // Request 5ms callbacks matching kBlock (240 frames) for lower Android AAudio latency.
    SDL_SetHint("SDL_AUDIO_DEVICE_SAMPLE_FRAMES", "240");

    bool use_s16 = false;
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, int(kRate)};
    auto pump = std::make_unique<Pump>(g_render, false);
    SDL_AudioStream* s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Feed, pump.get());
    if (!s) {
        LOGW("audio: F32 stream open failed (%s: %s), retrying S16", reason, SDL_GetError());
        use_s16 = true;
        spec.format = SDL_AUDIO_S16;
        pump = std::make_unique<Pump>(g_render, true);
        s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Feed, pump.get());
    }
    if (!s) {
        LOGE("audio: no output device (%s): %s", reason, SDL_GetError());
        return false;
    }

    g_stream = s;
    g_pump = std::move(pump);
    g_stream_open.store(true, std::memory_order_release);
    const int64_t now = NowMs();
    g_last_feed_ms.store(now, std::memory_order_relaxed);
    g_last_reopen_ms.store(now, std::memory_order_relaxed);
    LOGI("audio: %s %s output through %s (%s)",
         IsSurround() ? "5.1 folded to stereo" : "stereo",
         use_s16 ? "S16" : "F32",
         SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "unknown",
         reason);
    if (!g_paused.load(std::memory_order_relaxed)) {
        g_unpaused_ms.store(now, std::memory_order_relaxed);
        if (!SDL_ResumeAudioStreamDevice(g_stream)) {
            LOGW("audio: SDL_ResumeAudioStreamDevice failed (%s): %s", reason, SDL_GetError());
        }
    }
    return true;
}

}  // namespace

// a 5.1 mix only when the player asks for it: phones and tablets play stereo
bool IsSurround() { return g_mode == kOutputSurround; }

bool IsMono() { return g_mode == kOutputMono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) LOGI("audio: output %u", mode);
}

void SetPaused(bool paused) {
    std::lock_guard<std::mutex> lock(g_stream_mu);
    const bool prev = g_paused.exchange(paused, std::memory_order_acq_rel);
    if (prev == paused && (paused || g_stream != nullptr)) return;
    if (paused) {
        if (g_stream) {
            SDL_PauseAudioStreamDevice(g_stream);
            SDL_ClearAudioStream(g_stream);
        }
        return;
    }
    const int64_t now = NowMs();
    g_unpaused_ms.store(now, std::memory_order_relaxed);
    g_last_feed_ms.store(now, std::memory_order_relaxed);
    if (!g_started.load(std::memory_order_acquire)) return;
    if (!g_stream || SDL_GetAudioStreamDevice(g_stream) == 0) {
        OpenStreamLocked("resume_reopen");
        return;
    }
    SDL_ClearAudioStream(g_stream);
    if (!SDL_ResumeAudioStreamDevice(g_stream)) {
        LOGW("audio: resume failed (%s), reopening stream", SDL_GetError());
        OpenStreamLocked("resume_failed");
    }
}

void OnDeviceEvent(uint32_t event_type) {
    if (!g_started.load(std::memory_order_acquire)) return;
    if (event_type == SDL_EVENT_AUDIO_DEVICE_REMOVED ||
        event_type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED) {
        g_reopen_requested.store(true, std::memory_order_release);
    } else if (event_type == SDL_EVENT_AUDIO_DEVICE_ADDED ||
               event_type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        const int64_t now = NowMs();
        const int64_t last_feed = g_last_feed_ms.load(std::memory_order_relaxed);
        if (!g_stream_open.load(std::memory_order_acquire) || (last_feed > 0 && now - last_feed > 400)) {
            g_reopen_requested.store(true, std::memory_order_release);
        }
    }
}

void Tick() {
    if (!g_started.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire)) return;
    const int64_t now = NowMs();
    const bool requested = g_reopen_requested.exchange(false, std::memory_order_acq_rel);
    const int64_t last_feed = g_last_feed_ms.load(std::memory_order_relaxed);
    const int64_t unpaused = g_unpaused_ms.load(std::memory_order_relaxed);
    const bool stalled = (last_feed > 0 && (now - last_feed) > kStallThresholdMs &&
                          (now - unpaused) > kStallThresholdMs);
    const bool is_open = g_stream_open.load(std::memory_order_acquire);
    if (!requested && !stalled && is_open) return;
    const int64_t last_reopen = g_last_reopen_ms.load(std::memory_order_relaxed);
    if (!requested && (now - last_reopen) < kReopenCooldownMs) return;

    std::lock_guard<std::mutex> lock(g_stream_mu);
    if (g_paused.load(std::memory_order_acquire)) return;
    const char* reason = requested ? "device_change" : (g_stream == nullptr ? "null_stream" : "watchdog_stall");
    if (stalled) {
        LOGW("audio: output stalled (%lldms without callback), reopening stream",
             static_cast<long long>(now - last_feed));
    }
    OpenStreamLocked(reason);
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::lock_guard<std::mutex> lock(g_stream_mu);
    g_render = std::move(render);
    g_started.store(true, std::memory_order_release);
    OpenStreamLocked("startup");
}

}  // namespace audio
