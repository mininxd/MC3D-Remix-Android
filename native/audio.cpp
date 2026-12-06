// mixer output through an SDL audio stream (AAudio underneath): the 5.1 mix folded to the stereo pair Android plays
#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cmath>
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
constexpr uint32_t kBlock = kRate / 100;  // frames the mixer renders a call: 10 ms

std::atomic<uint32_t> g_mode{kOutputAuto};
std::atomic<bool> g_paused{false};
SDL_AudioStream* g_stream = nullptr;

struct Pump {
    explicit Pump(std::function<void(float*, uint32_t)> fn) : render(std::move(fn)) {}
    std::function<void(float*, uint32_t)> render;
    std::vector<float> mix = std::vector<float>(kBlock * kChannels);
    std::vector<float> out;  // stereo frames rendered, not yet handed to SDL
    size_t out_pos = 0;
};

// Fast C1-continuous soft-knee limiter (no libm tanh overhead) so multi-voice gameplay mixes
// (radio + engine + SFX + reverb) never hard-clip or distort on Android AAudio float output.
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
void Fold(const float* in, uint32_t frames, bool mono, std::vector<float>& out) {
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
        out.push_back(SoftLimit(l, clipped, nans));
        out.push_back(SoftLimit(r, clipped, nans));
    }
    game::objlog::RecordAudioOutputStats(peak_l, peak_r, clipped, nans);
}

void SDLCALL Feed(void* user, SDL_AudioStream* stream, int additional, int) {
#if defined(__ANDROID__) || defined(__linux__)
    static std::once_flag s_prio_once;
    std::call_once(s_prio_once, [] { ::setpriority(PRIO_PROCESS, 0, -16); });
#endif
    auto& p = *static_cast<Pump*>(user);
    constexpr int kFrameBytes = 2 * sizeof(float);
    const size_t want = size_t(std::max(additional, 0) / kFrameBytes) * 2;
    if (!want) return;
    if (p.out_pos == p.out.size()) {
        p.out.clear();
        p.out_pos = 0;
    } else if (p.out_pos > 4096) {
        p.out.erase(p.out.begin(), p.out.begin() + std::ptrdiff_t(p.out_pos));
        p.out_pos = 0;
    }
    while (p.out.size() - p.out_pos < want) {
        p.render(p.mix.data(), kBlock);
        Fold(p.mix.data(), kBlock, g_mode == kOutputMono, p.out);
    }
    SDL_PutAudioStreamData(stream, p.out.data() + p.out_pos, int(want * sizeof(float)));
    p.out_pos += want;
    if (p.out_pos == p.out.size()) {
        p.out.clear();
        p.out_pos = 0;
    }
}

}  // namespace

// a 5.1 mix only when the player asks for it: phones and tablets play stereo
bool IsSurround() { return g_mode == kOutputSurround; }

bool IsMono() { return g_mode == kOutputMono; }

void SetOutputMode(uint32_t mode) {
    if (g_mode.exchange(mode) != mode) LOGI("audio: output %u", mode);
}

void SetPaused(bool paused) {
    if (g_paused.exchange(paused) == paused || !g_stream) return;
    if (paused) SDL_PauseAudioStreamDevice(g_stream);
    else SDL_ResumeAudioStreamDevice(g_stream);
}

void StartOutput(std::function<void(float*, uint32_t)> render) {
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        LOGE("audio: SDL audio unavailable, no sound: %s", SDL_GetError());
        return;
    }
    // Request 10ms audio callbacks matching kBlock (480 frames) to avoid Android AAudio/OpenSLES
    // multi-frame buffering delay.
    SDL_SetHint("SDL_AUDIO_DEVICE_SAMPLE_FRAMES", "480");
    SDL_AudioSpec spec{SDL_AUDIO_F32, 2, int(kRate)};
    auto* pump = new Pump(std::move(render));
    g_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, Feed, pump);
    if (!g_stream) {
        LOGE("audio: no output device, no sound: %s", SDL_GetError());
        delete pump;
        return;
    }
    LOGI("audio: %s output through %s", IsSurround() ? "5.1 folded to stereo" : "stereo", SDL_GetCurrentAudioDriver());
    if (!g_paused) SDL_ResumeAudioStreamDevice(g_stream);
}

}  // namespace audio
