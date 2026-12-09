#pragma once
// Public exports for 3D model, texture load, particle/neon, audio, and per-object draw accuracy logging (object_logs.txt).

#include <cstdint>

#include "gpu/state.h"

namespace game {
namespace objlog {

void Init();
void SetDrawHint(const char* tag, uint32_t obj_va);
void ClearDrawHint();

void LogModelLoad(const char* kind, const char* name, uint32_t obj_va, uint32_t aux);
void LogResourcePageIn(const char* kind, uint32_t rsc_va, uint32_t arr_va, uint32_t count);
void LogDrawState(const gpu::State& s);
void OnSwapSummary();

// Lightweight render/runtime audit hooks for object_logs.txt (active only when debug_logging is true).
enum class RenderStat : uint32_t {
    D3dAddFast = 0,
    D3dRelFast,
    D3dRelSlow,
    D3dRelZeroGuard,
    D3dSwapNoLock,
    RtSends,
    RtTexDelta,
    RtPalDelta,
    RtVbDelta,
    RtTgtDelta,
    RtWrDedup,
    RtReadBack,
    RtDirtyDesync,
    RtSkipDiffErr,
    VkDraws,
    VkCulled,
    VkSubClears,
    VkClampUnitUv,
    VkClampPreRt,
    VkWaitValBlocked,
    VkScene3dDraws,
    VkPostFxPasses,
    Count
};
void BumpRenderStat(RenderStat stat, uint64_t delta = 1u);
void LogRenderAudit(bool is_error, const char* tag, uint64_t dedup_key, const char* fmt, ...);
void LogRenderAuditInfo(const char* tag, uint64_t dedup_key, const char* fmt, ...);

// Audio telemetry hooks (called from src/sound/*, src/game/game.cpp, native/audio.cpp).
void LogAudioVoice(const char* event, uint32_t obj_va, bool is_stream, uint16_t tag, uint16_t channels,
                   uint32_t rate, uint16_t bits, bool is_3d, uint8_t nbins, const uint8_t* bins,
                   const int32_t* bin_mb, uint32_t max_packets, uint32_t callback_va);
void LogAudioPitch(uint32_t obj_va, bool is_stream, uint32_t base_rate, int32_t raw_pitch, uint32_t freq_hz);
void LogAudioIssue(bool is_error, const char* tag, uint32_t obj_va, const char* detail);
void RecordAudioPacketEvent(int kind);  // 0=submit, 1=complete, 2=flush, 3=underrun, 4=misaligned
void RecordAudioPumpEvent(bool from_bg_thread);
void RecordAudioRenderStats(uint32_t active_streams, uint32_t active_buffers, float reverb_peak);
void RecordAudioOutputStats(float peak_l, float peak_r, uint32_t clipped_samples, uint32_t nan_samples);

// Online multiplayer telemetry hooks (called from src/game/cheats_hook.cpp).
struct OnlineTelemetrySnapshot {
    bool active = false;
    bool connected = false;
    int32_t city_id = -1;
    uint32_t peers_total = 0u;
    uint32_t bound_racers = 0u;
    uint32_t bound_ambient = 0u;
    uint32_t native_ai_count = 0u;
    uint32_t suv_count = 0u;
    uint32_t sleeping_count = 0u;
    uint32_t ghost_count = 0u;
    uint32_t lod_tier = 0u;
    float nearest_dist_m = 9999.0f;
    float max_peer_speed_kmh = 0.0f;
    uint64_t ics_sync_count = 0u;
    uint64_t collider_skip_count = 0u;
    uint64_t dmg_clamp_count = 0u;
    uint64_t up_anomaly_count = 0u;
};
void RecordOnlineStats(const OnlineTelemetrySnapshot& snap);
void LogOnlineEvent(bool is_warn, const char* tag, uint64_t dedup_key, const char* fmt, ...);

}  // namespace objlog
}  // namespace game
