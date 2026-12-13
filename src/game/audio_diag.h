#pragma once
// Lock-free, RT-audio-safe deep sound diagnostics:
// Captures why playing DirectSound buffers (such as looping car engine voices) go silent
// (mixbin mute, 3D distance/NaN attenuation, zero volume/headroom, null data/bad region,
// mixer lock contention, or output stalls/reopens) without ever blocking the mixer thread.

#include <cstdint>

namespace game {
namespace audio_diag {

enum class SilentReason : uint8_t {
    None = 0,
    MuteVolume = 1,   // volume <= 0 or headroom <= 0
    MuteMixBin = 2,   // volume > 0, has speaker bins, but all directional speaker bins <= -10000 mB
    Mute3dDist = 3,   // 3D attenuation dropped gain to 0 (beyond max_dist / rolloff)
    Mute3dNan = 4,    // 3D position / listener / gain produced NaN/Inf
    NullData = 5,     // buffer data pointer is null or region end <= start
    ZeroLanes = 6,    // other zero-gain mix result (e.g. non-speaker bins only)
};

struct BlockCounts {
    uint32_t active_buffers = 0;
    uint32_t audible_buffers = 0;
    uint32_t looping_buffers = 0;
    uint32_t audible_looping = 0;
    uint32_t mute_vol = 0;
    uint32_t mute_bin = 0;
    uint32_t mute_3d = 0;
    uint32_t null_data = 0;
};

struct SummarySnapshot {
    uint32_t active_buffers = 0;
    uint32_t audible_buffers = 0;
    uint32_t looping_buffers = 0;
    uint32_t audible_looping = 0;
    uint32_t mute_vol = 0;
    uint32_t mute_bin = 0;
    uint32_t mute_3d = 0;
    uint32_t null_data = 0;
    uint64_t lock_misses = 0;
    uint64_t output_reopens = 0;
    uint64_t output_stalls = 0;
};

// Called from the audio mixer/output threads (lock-free, zero I/O, zero allocations).
void RecordBlock(const BlockCounts& counts);
void RecordLockMiss();
void RecordOutputEvent(bool is_stall);
void ReportSilentVoiceRT(SilentReason reason, uint32_t obj_va, bool looping, bool is3d,
                         uint16_t channels, uint32_t rate, uint32_t freq, uint8_t nbins,
                         float volume, float dist, float min_dist, float max_dist);

// Called from the render/swap thread inside object_logger::RecordFrame().
void FlushPendingWarnings();
SummarySnapshot ReadSummary();

}  // namespace audio_diag
}  // namespace game
