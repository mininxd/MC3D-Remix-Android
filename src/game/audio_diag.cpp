#include "game/audio_diag.h"

#include "common/options.h"
#include "game/object_logger.h"

#include <atomic>
#include <cstdio>

namespace game {
namespace audio_diag {

namespace {

std::atomic<uint32_t> g_active_buf{0};
std::atomic<uint32_t> g_audible_buf{0};
std::atomic<uint32_t> g_looping_buf{0};
std::atomic<uint32_t> g_audible_looping{0};
std::atomic<uint32_t> g_mute_vol{0};
std::atomic<uint32_t> g_mute_bin{0};
std::atomic<uint32_t> g_mute_3d{0};
std::atomic<uint32_t> g_null_data{0};
std::atomic<uint64_t> g_lock_misses{0};
std::atomic<uint64_t> g_output_reopens{0};
std::atomic<uint64_t> g_output_stalls{0};

struct PendingSlot {
    // 0 = empty, 1 = writing (RT thread), 2 = ready (flush thread)
    std::atomic<uint32_t> state{0};
    SilentReason reason = SilentReason::None;
    uint32_t obj_va = 0;
    bool looping = false;
    bool is3d = false;
    uint16_t channels = 0;
    uint32_t rate = 0;
    uint32_t freq = 0;
    uint8_t nbins = 0;
    float volume = 0.0f;
    float dist = 0.0f;
    float min_dist = 0.0f;
    float max_dist = 0.0f;
};

constexpr size_t kPendingSlots = 8;
PendingSlot g_slots[kPendingSlots];
std::atomic<uint32_t> g_reported_reasons_mask{0};

const char* ReasonName(SilentReason r) {
    switch (r) {
        case SilentReason::MuteVolume: return "MUTE_VOL";
        case SilentReason::MuteMixBin: return "MUTE_MIXBIN";
        case SilentReason::Mute3dDist: return "MUTE_3D_DIST";
        case SilentReason::Mute3dNan:  return "MUTE_3D_NAN";
        case SilentReason::NullData:   return "NULL_DATA";
        case SilentReason::ZeroLanes:  return "ZERO_LANES";
        default:                       return "NONE";
    }
}

}  // namespace

void RecordBlock(const BlockCounts& c) {
    g_active_buf.store(c.active_buffers, std::memory_order_relaxed);
    g_audible_buf.store(c.audible_buffers, std::memory_order_relaxed);
    g_looping_buf.store(c.looping_buffers, std::memory_order_relaxed);
    g_audible_looping.store(c.audible_looping, std::memory_order_relaxed);
    g_mute_vol.store(c.mute_vol, std::memory_order_relaxed);
    g_mute_bin.store(c.mute_bin, std::memory_order_relaxed);
    g_mute_3d.store(c.mute_3d, std::memory_order_relaxed);
    g_null_data.store(c.null_data, std::memory_order_relaxed);
}

void RecordLockMiss() {
    g_lock_misses.fetch_add(1u, std::memory_order_relaxed);
}

void RecordOutputEvent(bool is_stall) {
    g_output_reopens.fetch_add(1u, std::memory_order_relaxed);
    if (is_stall) {
        g_output_stalls.fetch_add(1u, std::memory_order_relaxed);
    }
}

void ReportSilentVoiceRT(SilentReason reason, uint32_t obj_va, bool looping, bool is3d,
                         uint16_t channels, uint32_t rate, uint32_t freq, uint8_t nbins,
                         float volume, float dist, float min_dist, float max_dist) {
    if (!game::Opt().debug_logging) return;
    if (reason == SilentReason::None || reason == SilentReason::MuteVolume) return;

    // Rate-limit on RT thread: at most 1 capture per (reason, looping) pair until flushed/logged,
    // plus hard cap via object_logger's own dedup so RT overhead stays near zero.
    const uint32_t bit = 1u << ((static_cast<uint32_t>(reason) & 7u) + (looping ? 8u : 0u));
    if ((g_reported_reasons_mask.load(std::memory_order_relaxed) & bit) != 0u) return;

    for (size_t i = 0; i < kPendingSlots; ++i) {
        uint32_t expected = 0u;
        if (g_slots[i].state.compare_exchange_strong(expected, 1u, std::memory_order_acquire,
                                                     std::memory_order_relaxed)) {
            g_slots[i].reason = reason;
            g_slots[i].obj_va = obj_va;
            g_slots[i].looping = looping;
            g_slots[i].is3d = is3d;
            g_slots[i].channels = channels;
            g_slots[i].rate = rate;
            g_slots[i].freq = freq;
            g_slots[i].nbins = nbins;
            g_slots[i].volume = volume;
            g_slots[i].dist = dist;
            g_slots[i].min_dist = min_dist;
            g_slots[i].max_dist = max_dist;
            g_reported_reasons_mask.fetch_or(bit, std::memory_order_relaxed);
            g_slots[i].state.store(2u, std::memory_order_release);
            return;
        }
    }
}

void FlushPendingWarnings() {
    if (!game::Opt().debug_logging) return;
    for (size_t i = 0; i < kPendingSlots; ++i) {
        if (g_slots[i].state.load(std::memory_order_acquire) != 2u) continue;
        char detail[256];
        std::snprintf(detail, sizeof(detail),
                      "reason=%s loop=%u 3d=%u ch=%u rate=%u freq=%u bins=%u vol=%.3f dist=%.1f range=(%.1f..%.1f) online=%u",
                      ReasonName(g_slots[i].reason),
                      g_slots[i].looping ? 1u : 0u,
                      g_slots[i].is3d ? 1u : 0u,
                      static_cast<unsigned>(g_slots[i].channels),
                      g_slots[i].rate,
                      g_slots[i].freq,
                      static_cast<unsigned>(g_slots[i].nbins),
                      g_slots[i].volume,
                      g_slots[i].dist,
                      g_slots[i].min_dist,
                      g_slots[i].max_dist,
                      game::Opt().online_mode ? 1u : 0u);
        const bool is_error = (g_slots[i].reason == SilentReason::NullData ||
                               g_slots[i].reason == SilentReason::Mute3dNan);
        game::objlog::LogAudioIssue(is_error, "VOICE_SILENT", g_slots[i].obj_va, detail);
        g_slots[i].state.store(0u, std::memory_order_release);
    }
}

SummarySnapshot ReadSummary() {
    SummarySnapshot out{};
    out.active_buffers = g_active_buf.load(std::memory_order_relaxed);
    out.audible_buffers = g_audible_buf.load(std::memory_order_relaxed);
    out.looping_buffers = g_looping_buf.load(std::memory_order_relaxed);
    out.audible_looping = g_audible_looping.load(std::memory_order_relaxed);
    out.mute_vol = g_mute_vol.load(std::memory_order_relaxed);
    out.mute_bin = g_mute_bin.load(std::memory_order_relaxed);
    out.mute_3d = g_mute_3d.load(std::memory_order_relaxed);
    out.null_data = g_null_data.load(std::memory_order_relaxed);
    out.lock_misses = g_lock_misses.load(std::memory_order_relaxed);
    out.output_reopens = g_output_reopens.load(std::memory_order_relaxed);
    out.output_stalls = g_output_stalls.load(std::memory_order_relaxed);
    return out;
}

}  // namespace audio_diag
}  // namespace game
