// Low-latency Android audio output via Google Oboe (AAudio Exclusive/LowLatency with OpenSL ES fallback).
// Folds the 5.1 Xbox mixer output to stereo/mono with zero-allocation real-time callbacks,
// LatencyTuner dynamic buffer sizing, and automatic disconnect/route-change recovery.
#include <SDL3/SDL_events.h>
#include <jni.h>
#include <oboe/Oboe.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "audio/output.h"
#include "core/log.h"
#include "game/audio_diag.h"
#include "game/object_logger.h"

namespace audio {

namespace {

constexpr float kCentreFold = 0.707f;
constexpr uint32_t kBlock = kRate / 200;  // 5ms (240 frames) sub-blocks for tight mixer lock granularity
constexpr int64_t kStallThresholdMs = 1200;
constexpr int64_t kReopenCooldownMs = 1500;

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<uint32_t> g_engine{kEngineAuto};
std::atomic<uint32_t> g_auto_tier{0};
std::atomic<uint32_t> g_consec_stalls{0};
std::atomic<bool> g_paused{false};
std::atomic<bool> g_started{false};
std::atomic<bool> g_stream_open{false};
std::atomic<bool> g_reopen_requested{false};
std::atomic<int64_t> g_last_feed_ms{0};
std::atomic<int64_t> g_unpaused_ms{0};
std::atomic<int64_t> g_last_reopen_ms{0};

std::mutex g_stream_mu;
std::function<void(float*, uint32_t)> g_render;

// Fast C1-continuous soft-knee limiter (no libm tanh overhead) so multi-voice gameplay mixes
// (radio + engine + SFX + reverb) never hard-clip or distort on Android output.
inline float SoftLimit(float x, uint32_t& clipped, uint32_t& nans) {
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

// Folds 5.1 mix directly into Oboe's output buffer with zero heap allocations.
void FoldDirect(const float* in, uint32_t frames, bool mono, bool use_s16, void* dst, uint32_t frame_offset) {
    float peak_l = 0.0f;
    float peak_r = 0.0f;
    uint32_t clipped = 0u;
    uint32_t nans = 0u;
    constexpr float kFoldHeadroom = 0.45f;

    if (use_s16) {
        auto* out = static_cast<int16_t*>(dst) + static_cast<size_t>(frame_offset) * 2u;
        for (uint32_t i = 0; i < frames; ++i) {
            const float* f = in + static_cast<size_t>(i) * kChannels;
            const float c = f[Centre] * kCentreFold;
            float l = (f[FrontLeft] + c + f[BackLeft]) * kFoldHeadroom;
            float r = (f[FrontRight] + c + f[BackRight]) * kFoldHeadroom;
            if (mono) l = r = (l + r) * 0.5f;
            if (std::isfinite(l)) peak_l = std::max(peak_l, std::fabs(l));
            if (std::isfinite(r)) peak_r = std::max(peak_r, std::fabs(r));
            const float sl = SoftLimit(l, clipped, nans);
            const float sr = SoftLimit(r, clipped, nans);
            out[i * 2u + 0u] = static_cast<int16_t>(std::lround(std::clamp(sl, -1.0f, 1.0f) * 32767.0f));
            out[i * 2u + 1u] = static_cast<int16_t>(std::lround(std::clamp(sr, -1.0f, 1.0f) * 32767.0f));
        }
    } else {
        auto* out = static_cast<float*>(dst) + static_cast<size_t>(frame_offset) * 2u;
        for (uint32_t i = 0; i < frames; ++i) {
            const float* f = in + static_cast<size_t>(i) * kChannels;
            const float c = f[Centre] * kCentreFold;
            float l = (f[FrontLeft] + c + f[BackLeft]) * kFoldHeadroom;
            float r = (f[FrontRight] + c + f[BackRight]) * kFoldHeadroom;
            if (mono) l = r = (l + r) * 0.5f;
            if (std::isfinite(l)) peak_l = std::max(peak_l, std::fabs(l));
            if (std::isfinite(r)) peak_r = std::max(peak_r, std::fabs(r));
            out[i * 2u + 0u] = SoftLimit(l, clipped, nans);
            out[i * 2u + 1u] = SoftLimit(r, clipped, nans);
        }
    }
    game::objlog::RecordAudioOutputStats(peak_l, peak_r, clipped, nans);
}

class OboeCallback final : public oboe::AudioStreamCallback {
public:
    OboeCallback(std::function<void(float*, uint32_t)> fn, bool s16)
        : render_(std::move(fn)), use_s16_(s16), mix_(static_cast<size_t>(kBlock) * kChannels, 0.0f) {}

    void AttachTuner(oboe::AudioStream& stream) {
        tuner_ = std::make_unique<oboe::LatencyTuner>(stream);
    }

    oboe::DataCallbackResult onAudioReady(oboe::AudioStream*, void* audioData, int32_t numFrames) override {
        if (numFrames <= 0 || !audioData) return oboe::DataCallbackResult::Continue;
        if (g_paused.load(std::memory_order_acquire)) {
            const size_t bytes =
                static_cast<size_t>(numFrames) * 2u * (use_s16_ ? sizeof(int16_t) : sizeof(float));
            std::memset(audioData, 0, bytes);
            return oboe::DataCallbackResult::Stop;
        }
        g_last_feed_ms.store(NowMs(), std::memory_order_relaxed);

        if (tuner_) tuner_->tune();

        const bool mono = (g_mode.load(std::memory_order_relaxed) == kOutputMono);
        uint32_t done = 0u;
        const uint32_t total = static_cast<uint32_t>(numFrames);
        while (done < total) {
            const uint32_t chunk = std::min<uint32_t>(total - done, kBlock);
            render_(mix_.data(), chunk);
            FoldDirect(mix_.data(), chunk, mono, use_s16_, audioData, done);
            done += chunk;
        }
        return oboe::DataCallbackResult::Continue;
    }

    void onErrorBeforeClose(oboe::AudioStream*, oboe::Result error) override {
        g_stream_open.store(false, std::memory_order_release);
        LOGW("audio(oboe): stream error before close: %s", oboe::convertToText(error));
    }

    void onErrorAfterClose(oboe::AudioStream*, oboe::Result error) override {
        g_stream_open.store(false, std::memory_order_release);
        if (g_paused.load(std::memory_order_acquire)) return;
        LOGW("audio(oboe): stream closed (%s), scheduling reopen", oboe::convertToText(error));
        g_reopen_requested.store(true, std::memory_order_release);
    }

private:
    std::function<void(float*, uint32_t)> render_;
    bool use_s16_ = false;
    std::vector<float> mix_;
    std::unique_ptr<oboe::LatencyTuner> tuner_;
};

std::shared_ptr<oboe::AudioStream> g_stream;
std::unique_ptr<OboeCallback> g_callback;

void CloseStreamLocked() {
    g_stream_open.store(false, std::memory_order_release);
    if (g_stream) {
        g_stream->stop();
        g_stream->close();
        g_stream.reset();
    }
    // Destroy callback only AFTER g_stream->close() guarantees the audio thread has exited.
    g_callback.reset();
}

bool TryOpenOboe(bool use_s16, oboe::SharingMode sharing, oboe::AudioApi api,
                 std::shared_ptr<oboe::AudioStream>& out_stream,
                 std::unique_ptr<OboeCallback>& out_cb,
                 oboe::Result& out_err) {
    auto cb = std::make_unique<OboeCallback>(g_render, use_s16);
    oboe::AudioStreamBuilder builder;
    builder.setDirection(oboe::Direction::Output)
        ->setAudioApi(api)
        ->setPerformanceMode(oboe::PerformanceMode::LowLatency)
        ->setSharingMode(sharing)
        ->setUsage(oboe::Usage::Game)
        ->setContentType(oboe::ContentType::Music)
        ->setFormat(use_s16 ? oboe::AudioFormat::I16 : oboe::AudioFormat::Float)
        ->setChannelCount(oboe::ChannelCount::Stereo)
        ->setSampleRate(static_cast<int32_t>(kRate))
        ->setFramesPerDataCallback(static_cast<int32_t>(kBlock))
        ->setSampleRateConversionQuality(oboe::SampleRateConversionQuality::Medium)
        ->setDataCallback(cb.get())
        ->setErrorCallback(cb.get());

    std::shared_ptr<oboe::AudioStream> stream;
    out_err = builder.openStream(stream);
    if (out_err != oboe::Result::OK || !stream) return false;
    out_stream = std::move(stream);
    out_cb = std::move(cb);
    return true;
}

bool OpenStreamLocked(const char* reason) {
    if (!g_render) return false;
    CloseStreamLocked();

    std::shared_ptr<oboe::AudioStream> stream;
    std::unique_ptr<OboeCallback> cb;
    oboe::Result err = oboe::Result::ErrorInternal;
    bool use_s16 = false;

    struct OpenCandidate {
        bool s16;
        oboe::SharingMode sharing;
        oboe::AudioApi api;
    };
    const uint32_t engine = g_engine.load(std::memory_order_relaxed);
    const uint32_t tier = g_auto_tier.load(std::memory_order_relaxed);
    const uint32_t stalls = g_consec_stalls.load(std::memory_order_relaxed);

    OpenCandidate candidates[6];
    size_t count = 0;
    auto push = [&](bool s16, oboe::SharingMode sharing, oboe::AudioApi api) {
        if (count < sizeof(candidates) / sizeof(candidates[0])) {
            candidates[count++] = {s16, sharing, api};
        }
    };

    if (engine == kEngineOpenSLES) {
        push(false, oboe::SharingMode::Shared, oboe::AudioApi::OpenSLES);
        push(true, oboe::SharingMode::Shared, oboe::AudioApi::OpenSLES);
    } else if (engine == kEngineAAudio) {
        if (stalls < 2u) {
            push(false, oboe::SharingMode::Exclusive, oboe::AudioApi::AAudio);
        }
        push(false, oboe::SharingMode::Shared, oboe::AudioApi::AAudio);
        push(true, oboe::SharingMode::Shared, oboe::AudioApi::AAudio);
    } else {
        // Auto mode steps down across Exclusive -> Shared -> OpenSL ES after consecutive AAudio stalls.
        if (tier == 0u) {
            push(false, oboe::SharingMode::Exclusive, oboe::AudioApi::AAudio);
        }
        if (tier <= 1u) {
            push(false, oboe::SharingMode::Shared, oboe::AudioApi::AAudio);
            push(true, oboe::SharingMode::Shared, oboe::AudioApi::AAudio);
        }
        push(false, oboe::SharingMode::Shared, oboe::AudioApi::OpenSLES);
        push(true, oboe::SharingMode::Shared, oboe::AudioApi::OpenSLES);
    }

    bool opened = false;
    for (size_t i = 0; i < count; ++i) {
        if (TryOpenOboe(candidates[i].s16, candidates[i].sharing, candidates[i].api, stream, cb, err)) {
            use_s16 = candidates[i].s16;
            opened = true;
            break;
        }
    }
    if (!opened) {
        LOGE("audio(oboe): failed to open output stream (%s, engine=%u): %s",
             reason, engine, oboe::convertToText(err));
        return false;
    }

    // Use a 4-burst (~10-16ms, min 1024 frames) buffer with 512-frame callbacks (~93 Hz instead of 372 Hz)
    // to cut audio RT thread wakeups and sound::g_lock contention by 3-4x while keeping low racing latency.
    const int32_t burst = stream->getFramesPerBurst();
    const int32_t cap = stream->getBufferCapacityInFrames();
    if (burst > 0) {
        int32_t target_buf = std::max<int32_t>(burst * 4, 1024);
        if (cap > 0) target_buf = std::min<int32_t>(target_buf, cap);
        stream->setBufferSizeInFrames(target_buf);
    }
    cb->AttachTuner(*stream);

    g_stream = std::move(stream);
    g_callback = std::move(cb);
    g_stream_open.store(true, std::memory_order_release);

    const int64_t now = NowMs();
    g_last_feed_ms.store(now, std::memory_order_relaxed);
    g_last_reopen_ms.store(now, std::memory_order_relaxed);

    const auto lat = g_stream->calculateLatencyMillis();
    const double lat_ms = lat ? lat.value() : -1.0;
    LOGI("audio(oboe): %s %s api=%s sharing=%s perf=%s rate=%d burst=%d buf=%d/%d lat=%.1fms (%s)",
         IsSurround() ? "5.1 folded to stereo" : "stereo",
         use_s16 ? "I16" : "F32",
         oboe::convertToText(g_stream->getAudioApi()),
         oboe::convertToText(g_stream->getSharingMode()),
         oboe::convertToText(g_stream->getPerformanceMode()),
         g_stream->getSampleRate(),
         burst,
         g_stream->getBufferSizeInFrames(),
         g_stream->getBufferCapacityInFrames(),
         lat_ms,
         reason);

    if (!g_paused.load(std::memory_order_relaxed)) {
        g_unpaused_ms.store(now, std::memory_order_relaxed);
        const oboe::Result sr = g_stream->requestStart();
        if (sr != oboe::Result::OK) {
            LOGW("audio(oboe): requestStart failed (%s): %s", reason, oboe::convertToText(sr));
        }
    }
    return true;
}

}  // namespace

// a 5.1 mix only when the player asks for it: phones and tablets play stereo
bool IsSurround() { return g_mode == kOutputSurround; }

bool IsMono() { return g_mode == kOutputMono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) LOGI("audio(oboe): output %u", mode);
}

void SetAudioEngine(uint32_t engine) {
    if (engine > kEngineOpenSLES) engine = kEngineAuto;
    if (g_engine.exchange(engine) != engine) {
        g_consec_stalls.store(0u, std::memory_order_relaxed);
        g_auto_tier.store(0u, std::memory_order_relaxed);
        LOGI("audio(oboe): audio engine %u", engine);
        if (g_started.load(std::memory_order_acquire) &&
            !g_paused.load(std::memory_order_acquire)) {
            g_reopen_requested.store(true, std::memory_order_release);
        }
    }
}

uint32_t GetAudioEngine() {
    return g_engine.load(std::memory_order_relaxed);
}

void SetPaused(bool paused) {
    if (paused) {
        g_paused.store(true, std::memory_order_release);
        g_reopen_requested.store(false, std::memory_order_release);
        std::lock_guard<std::mutex> lock(g_stream_mu);
        if (g_stream) {
            LOGI("audio(oboe): pausing and closing output stream");
            CloseStreamLocked();
        }
        return;
    }
    std::lock_guard<std::mutex> lock(g_stream_mu);
    const bool prev = g_paused.exchange(false, std::memory_order_acq_rel);
    if (!prev && g_stream && g_stream_open.load(std::memory_order_acquire)) return;
    const int64_t now = NowMs();
    g_unpaused_ms.store(now, std::memory_order_relaxed);
    g_last_feed_ms.store(now, std::memory_order_relaxed);
    if (!g_started.load(std::memory_order_acquire)) return;

    const bool disconnected = !g_stream || !g_stream_open.load(std::memory_order_acquire) ||
                              g_stream->getState() == oboe::StreamState::Disconnected ||
                              g_stream->getState() == oboe::StreamState::Closed;
    if (disconnected) {
        OpenStreamLocked("resume_reopen");
        return;
    }
    const oboe::Result sr = g_stream->requestStart();
    if (sr != oboe::Result::OK) {
        LOGW("audio(oboe): resume failed (%s), reopening stream", oboe::convertToText(sr));
        OpenStreamLocked("resume_failed");
    }
}

void OnDeviceEvent(uint32_t event_type) {
    if (!g_started.load(std::memory_order_acquire) || g_paused.load(std::memory_order_acquire)) return;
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
    if (!requested && !stalled && is_open) {
        if (last_feed > 0 && (now - g_last_reopen_ms.load(std::memory_order_relaxed)) > 3000) {
            g_consec_stalls.store(0u, std::memory_order_relaxed);
        }
        return;
    }
    const int64_t last_reopen = g_last_reopen_ms.load(std::memory_order_relaxed);
    if (!requested && (now - last_reopen) < kReopenCooldownMs) return;

    std::lock_guard<std::mutex> lock(g_stream_mu);
    if (g_paused.load(std::memory_order_acquire)) return;
    // Re-check timing under g_stream_mu so a concurrent StartOutput/SetPaused cannot trigger a false stall.
    const int64_t now2 = NowMs();
    const bool req2 = requested || g_reopen_requested.exchange(false, std::memory_order_acq_rel);
    const int64_t feed2 = g_last_feed_ms.load(std::memory_order_relaxed);
    const int64_t unpaused2 = g_unpaused_ms.load(std::memory_order_relaxed);
    const int64_t reopen2 = g_last_reopen_ms.load(std::memory_order_relaxed);
    const bool open2 = g_stream_open.load(std::memory_order_acquire);
    const bool stalled2 = (feed2 > 0 && (now2 - feed2) > kStallThresholdMs &&
                           (now2 - unpaused2) > kStallThresholdMs);
    if (!req2 && !stalled2 && open2) return;
    if (!req2 && (now2 - reopen2) < kReopenCooldownMs) return;

    const char* reason = req2 ? "engine_or_device" : (!g_stream ? "null_stream" : "watchdog_stall");
    if (stalled2) {
        const uint32_t stalls = g_consec_stalls.fetch_add(1u, std::memory_order_relaxed) + 1u;
        if (g_engine.load(std::memory_order_relaxed) == kEngineAuto && stalls >= 2u) {
            const uint32_t cur_tier = g_auto_tier.load(std::memory_order_relaxed);
            if (cur_tier < 2u) {
                g_auto_tier.store(cur_tier + 1u, std::memory_order_relaxed);
                g_consec_stalls.store(0u, std::memory_order_relaxed);
                LOGW("audio(oboe): stepping down Auto engine tier %u -> %u after %u stalls",
                     cur_tier, cur_tier + 1u, stalls);
            }
        }
        LOGW("audio(oboe): output stalled (%lldms without callback), reopening stream",
             static_cast<long long>(now2 - feed2));
    } else if (req2) {
        g_consec_stalls.store(0u, std::memory_order_relaxed);
    }
    game::audio_diag::RecordOboeEvent(stalled2);
    OpenStreamLocked(reason);
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    std::lock_guard<std::mutex> lock(g_stream_mu);
    const int64_t now = NowMs();
    g_render = std::move(render);
    g_unpaused_ms.store(now, std::memory_order_relaxed);
    g_last_feed_ms.store(now, std::memory_order_relaxed);
    g_last_reopen_ms.store(now, std::memory_order_relaxed);
    g_started.store(true, std::memory_order_release);
    if (!g_paused.load(std::memory_order_acquire)) {
        OpenStreamLocked("startup");
    }
}

}  // namespace audio

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeSetAudioPaused(JNIEnv*, jclass, jboolean paused) {
    audio::SetPaused(paused != JNI_FALSE);
}
