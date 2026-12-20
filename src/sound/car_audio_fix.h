#pragma once
// Modular I3DL2/mixbin car engine audio fallback and lock-free RT-safe muted-voice diagnostics.

#include <cstdint>

namespace sound {
struct Voice;
}  // namespace sound

namespace sound_car_fix {

constexpr uint32_t kI3dl2SendBin = 10u;

// Evaluates whether a voice whose directional speaker bins (0..9 excluding LFE) are all muted
// or near-silent while keeping an active I3DL2 send (bin 10 > -2400 mB) needs a restrained dry
// stereo fallback so high-class / upgraded car synth layers never drop to total silence.
struct I3dl2FallbackState {
    bool enabled = false;
    float scale = 0.0f;
};

I3dl2FallbackState EvaluateI3dl2Fallback(const sound::Voice& v,
                                         const uint8_t* bin,
                                         uint32_t n,
                                         uint32_t per,
                                         uint32_t step,
                                         bool speakers,
                                         bool has_xtalk_bins,
                                         bool has_i3dl2_send,
                                         bool reverb_on);

// Lock-free RT-thread notification when a playing audible-volume voice resolves to zero gain
// across all outputs and sends. Zero mutexes, zero heap allocations, zero file I/O.
void ReportMutedVoiceRT(const sound::Voice& v, const uint8_t* bin, uint32_t n);

// Drains queued muted-voice warnings on the game thread (DirectSoundDoWork) into object_logs.txt.
void FlushMutedVoiceWarnings();

}  // namespace sound_car_fix
