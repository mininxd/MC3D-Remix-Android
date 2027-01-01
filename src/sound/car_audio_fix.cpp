#include "sound/car_audio_fix.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

#include "core/log.h"
#include "game/object_logger.h"
#include "sound/sound.h"

namespace sound_car_fix {

namespace {

constexpr uint32_t kMaxMutedSlots = 16u;

struct MutedSlot {
    std::atomic<uint8_t> state{0};  // 0=empty, 1=writing, 2=ready, 3=logged
    uint32_t obj = 0;
    uint16_t tag = 0;
    uint16_t channels = 0;
    uint32_t rate = 0;
    uint32_t freq = 0;
    uint8_t nbins = 0;
    uint8_t is3d = 0;
    uint8_t stream = 0;
    uint8_t bins[8]{};
    int32_t mbs[8]{};
    float volume = 0.0f;
    float headroom = 0.0f;
};

MutedSlot g_muted_slots[kMaxMutedSlots];
std::atomic<uint32_t> g_muted_count{0};

inline float FastDbLocal(int32_t hundredths) {
    if (hundredths <= -10000) return 0.0f;
    if (hundredths == 0) return 1.0f;
    return sound::Db(hundredths);
}

}  // namespace

I3dl2FallbackState EvaluateI3dl2Fallback(const sound::Voice& v,
                                         const uint8_t* bin,
                                         uint32_t n,
                                         uint32_t per,
                                         uint32_t step,
                                         bool speakers,
                                         bool has_xtalk_bins,
                                         bool has_i3dl2_send,
                                         bool reverb_on) {
    // Only the generated engine loops need a dry substitute for the missing DSP path.
    if (!has_i3dl2_send || v.stream || !v.looping || v.is3d ||
        v.tag != sound::kFormatPcm || v.channels != 1u || v.rate != audio::kRate) return {};
    float max_dir_bin = 0.0f;
    for (uint32_t c = 0; c < v.channels && c < 2u; ++c) {
        for (uint32_t s = c; s < per && s < n; s += step) {
            const uint32_t b = bin[s];
            if (b <= 9u && b != audio::Sub && v.bin_mb[b] > -10000) {
                max_dir_bin = std::max(max_dir_bin, FastDbLocal(v.bin_mb[b]));
            }
        }
    }
    const bool need_fallback =
        (!speakers || max_dir_bin < 0.01f) &&
        (!reverb_on || max_dir_bin < 0.002f) &&
        (has_xtalk_bins || !speakers || max_dir_bin < 0.01f);
    if (!need_fallback) return {};
    const float base_scale = reverb_on ? 0.18f : 0.35f;
    const float scale = (v.channels == 2u) ? (base_scale * 0.707f) : base_scale;
    return {true, scale};
}

void ReportMutedVoiceRT(const sound::Voice& v, const uint8_t* bin, uint32_t n) {
    if (v.volume <= 0.01f || v.headroom <= 0.01f) return;
    const uint32_t cnt = g_muted_count.load(std::memory_order_relaxed);
    if (cnt >= kMaxMutedSlots) return;
    for (uint32_t i = 0; i < kMaxMutedSlots; ++i) {
        uint8_t cur = g_muted_slots[i].state.load(std::memory_order_relaxed);
        if (cur >= 2u && g_muted_slots[i].obj == v.obj) return;
    }
    for (uint32_t i = 0; i < kMaxMutedSlots; ++i) {
        uint8_t expected = 0u;
        if (!g_muted_slots[i].state.compare_exchange_strong(expected, 1u, std::memory_order_acq_rel)) {
            continue;
        }
        MutedSlot& ms = g_muted_slots[i];
        ms.obj = v.obj;
        ms.tag = v.tag;
        ms.channels = v.channels;
        ms.rate = v.rate;
        ms.freq = v.freq;
        ms.nbins = static_cast<uint8_t>(std::min<uint32_t>(n, 8u));
        ms.is3d = v.is3d ? 1u : 0u;
        ms.stream = v.stream ? 1u : 0u;
        ms.volume = v.volume;
        ms.headroom = v.headroom;
        for (uint32_t k = 0; k < ms.nbins; ++k) {
            ms.bins[k] = bin[k];
            ms.mbs[k] = v.bin_mb[bin[k] & 31u];
        }
        ms.state.store(2u, std::memory_order_release);
        g_muted_count.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
}

void FlushMutedVoiceWarnings() {
    if (g_muted_count.load(std::memory_order_acquire) == 0u) return;
    for (uint32_t i = 0; i < kMaxMutedSlots; ++i) {
        uint8_t expected = 2u;
        if (!g_muted_slots[i].state.compare_exchange_strong(expected, 3u, std::memory_order_acq_rel)) {
            continue;
        }
        const MutedSlot& ms = g_muted_slots[i];
        char bins_str[160]{};
        size_t pos = 0;
        for (uint32_t k = 0; k < ms.nbins && pos + 20u < sizeof(bins_str); ++k) {
            pos += static_cast<size_t>(std::snprintf(
                bins_str + pos, sizeof(bins_str) - pos,
                "%s%u:%d", (k > 0u) ? "," : "", unsigned(ms.bins[k]), ms.mbs[k]));
        }
        char detail[280]{};
        std::snprintf(detail, sizeof(detail),
                      "stream=%u fmt=0x%X ch=%u rate=%u freq=%u 3d=%u vol=%.3f hr=%.3f bins=[%s]",
                      unsigned(ms.stream), unsigned(ms.tag), unsigned(ms.channels),
                      ms.rate, ms.freq, unsigned(ms.is3d), ms.volume, ms.headroom, bins_str);
        game::objlog::LogAudioIssue(false, "MUTED_VOICE_BINS", ms.obj, detail);
    }
}

}  // namespace sound_car_fix
