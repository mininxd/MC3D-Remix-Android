#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace online {

enum class State : int {
    Offline = 0,
    Connecting = 1,
    Connected = 2,
    Error = 3,
};

struct CityStats {
    uint32_t total = 0;
    uint32_t sandiego = 0;
    uint32_t atlanta = 0;
    uint32_t detroit = 0;
    uint32_t tokyo = 0;
};

struct RemoteArrow {
    uint32_t player_id = 0;
    float screen_x = 0.0f;
    float screen_y = 0.0f;
    float size_px = 18.0f;
    float distance_m = 0.0f;
    std::string nickname;
};

constexpr uint32_t kVehFlagBraking    = 1u << 0;
constexpr uint32_t kVehFlagHandbrake  = 1u << 1;
constexpr uint32_t kVehFlagNosActive  = 1u << 2;
constexpr uint32_t kVehFlagReverse    = 1u << 3;
constexpr uint32_t kVehFlagThrottle   = 1u << 4;
constexpr uint32_t kVehFlagGhost      = 1u << 5;
constexpr uint32_t kVehFlagHorn       = 1u << 6;
constexpr uint32_t kVehFlagHeadlights = 1u << 7;
constexpr uint32_t kVehFlagSiren      = 1u << 24;
constexpr uint32_t kVehFlagHydraulics = 1u << 25;
constexpr uint32_t kVehFlagBurnout    = 1u << 26;
constexpr uint32_t kVehFlagWrecked    = 1u << 27;
constexpr uint32_t kVehDamageShift    = 28u;
constexpr uint32_t kVehDamageMask     = 0xFu << kVehDamageShift;

inline uint32_t PackVehicleVisualFlags(bool braking, bool handbrake, bool nos_active,
                                       bool reverse_gear, float brake_amt, float throttle_amt,
                                       bool ghost_mode = false, bool horn = false,
                                       bool headlights = false, bool siren = false,
                                       bool hydraulics = false, bool burnout = false,
                                       bool wrecked = false, float damage_norm = 0.0f) {
    auto to_u8 = [](float v) -> uint32_t {
        if (!(v > 0.0f)) return 0u;
        if (v >= 1.0f) return 255u;
        return static_cast<uint32_t>(v * 255.0f + 0.5f);
    };
    auto to_u4 = [](float v) -> uint32_t {
        if (!(v > 0.0f)) return 0u;
        if (v >= 1.0f) return 15u;
        return static_cast<uint32_t>(v * 15.0f + 0.5f);
    };
    uint32_t flags = 0u;
    if (braking || brake_amt > 0.08f) flags |= kVehFlagBraking;
    if (handbrake) flags |= kVehFlagHandbrake;
    if (nos_active) flags |= kVehFlagNosActive;
    if (reverse_gear) flags |= kVehFlagReverse;
    if (throttle_amt > 0.08f) flags |= kVehFlagThrottle;
    if (ghost_mode) flags |= kVehFlagGhost;
    if (horn) flags |= kVehFlagHorn;
    if (headlights) flags |= kVehFlagHeadlights;
    if (siren) flags |= kVehFlagSiren;
    if (hydraulics) flags |= kVehFlagHydraulics;
    if (burnout) flags |= kVehFlagBurnout;
    if (wrecked) flags |= kVehFlagWrecked;
    flags |= (to_u8(brake_amt) & 0xFFu) << 8;
    flags |= (to_u8(throttle_amt) & 0xFFu) << 16;
    flags |= (to_u4(damage_norm) & 0xFu) << kVehDamageShift;
    return flags;
}

inline float UnpackBrakeAmount(uint32_t visual_flags) {
    return static_cast<float>((visual_flags >> 8) & 0xFFu) * (1.0f / 255.0f);
}

inline float UnpackThrottleAmount(uint32_t visual_flags) {
    return static_cast<float>((visual_flags >> 16) & 0xFFu) * (1.0f / 255.0f);
}

inline float UnpackDamageNormalized(uint32_t visual_flags) {
    return static_cast<float>((visual_flags >> kVehDamageShift) & 0xFu) * (1.0f / 15.0f);
}

struct VehicleAppearance {
    std::string model;          // MC3 vehicle name (e.g. "vp_is300_04")
    uint8_t paint_finish = 0;   // mcVehicleData + 0x3F (SetPart type 4)
    uint8_t paint_color = 0;    // mcVehicleData + 0x40 (SetPart type 5)
    uint16_t rim_id = 0;        // mcVehicleData + 0x78 (SetPart type 1)
    std::string custom_b64;     // Base64 of mcVehicleData + 0x0C..+0xE2 (215 bytes: bodykits, spoilers, vinyls, neon, tint, plate)
    std::string nickname;       // Peer display nickname (populated by CollectKnownPeerVehicles for native race standings)
};

struct LocalVehicleKinematics {
    float vel[3]{};             // World-space linear velocity (m/s)
    float yaw_rate = 0.0f;      // World-space yaw angular velocity (rad/s)
    float steer = 0.0f;         // Front wheel steering input (-1..+1)
    uint32_t visual_flags = 0u; // kVehFlag* + quantized brake/throttle
};

struct RemoteVehicleState {
    uint32_t player_id = 0;
    uint32_t city_id = 0;
    float mat34[12]{};  // AGE Matrix34: a[3], b[3], c[3], d[3] (pos = d)
    float speed_mps = 0.0f;
    float vel[3]{};
    float yaw_rate = 0.0f;
    float steer = 0.0f;
    uint32_t visual_flags = 0u;
    uint32_t rx_age_ms = 0u;
    bool has_v2_kinematics = false;
    VehicleAppearance vehicle;
    std::string nickname;
    std::string user_id;  // Persistent 8-digit numeric user ID (empty for AI bots)
    int bot_mode = -1;  // -1 = real player, 0 = stationary bot (--bot), 1 = autobot (--autobot)
};

struct RaceRoomMember {
    uint32_t player_id = 0u;
    std::string nickname;
};

struct RaceRoomInfo {
    uint16_t race_id = 0u;
    uint32_t host_id = 0u;
    std::vector<RaceRoomMember> members;
    bool local_joined = false;
    bool local_is_host = false;
    bool arcade_mode = false;
    bool any_zone_special = false;
    int8_t city = -1;
    int16_t loc_idx = -1;
};

struct ActiveRaceRoomMeta {
    uint16_t race_id = 0u;
    int8_t city = -1;
    int16_t loc_idx = -1;
};

struct PendingRaceLaunch {
    uint16_t race_id = 0u;
    uint32_t host_id = 0u;
    std::vector<uint32_t> member_ids;
    bool arcade_mode = false;
    bool disable_all_specials = false;
    int8_t city = -1;
    int16_t loc_idx = -1;
};

struct ChatMessage {
    uint32_t player_id = 0u;
    std::string sender;
    std::string text;
    uint64_t timestamp_ms = 0u;
    bool is_system = false;
};

void RaceRoomJoinOrCreate(uint16_t race_id, bool local_arcade_mode = false,
                          int8_t city = -1, int16_t loc_idx = -1, bool local_zone_special = false);
void RaceRoomLeave(uint16_t race_id = 0u);
void RaceRoomStart(uint16_t race_id);
void SetLocalArcadeMode(bool enabled);
void SetLocalZoneSpecial(bool has_zone_special);
void ReportPeerVehicleZoneClass(uint32_t player_id, bool is_zone_class);
void SetLocalNoTraffic(bool enabled, bool in_public_cheat_room);
bool GetEffectiveOnlineNoTraffic(bool local_no_traffic, bool in_public_cheat_room);
bool GetRaceRoomInfo(uint16_t race_id, RaceRoomInfo& out);
void CollectActiveRaceRoomIds(std::vector<uint16_t>& out);
void CollectActiveRaceRoomMetas(std::vector<ActiveRaceRoomMeta>& out);
uint16_t GetLocalJoinedRaceId();
bool ConsumePendingRaceLaunch(PendingRaceLaunch& out);
bool IsInOnlineRaceSession();
bool IsOnlineRaceHost();
bool IsOnlineRaceArcadeMode();
bool IsOnlineRaceAllSpecialsDisabled();
uint16_t GetOnlineRaceSessionRaceId();
uint32_t GetOnlineRaceSessionGen();
bool GetActiveOnlineRaceMeta(uint16_t& race_id_out, int8_t& city_out, int16_t& loc_idx_out);
size_t GetOnlineRaceOtherPlayerCount();
int GetLocalOnlineRaceGridSlot();
void SetOnlineRaceSession(bool active, uint16_t race_id = 0u,
                          const std::vector<uint32_t>& member_ids = {},
                          bool local_is_host = false,
                          bool arcade_mode = false,
                          bool disable_all_specials = false,
                          int8_t city = -1,
                          int16_t loc_idx = -1,
                          uint32_t host_id = 0u);
void NotifyOnlineRaceLoaded(uint16_t race_id, bool force_send = false);
bool IsOnlineRaceStartBarrierWaiting();
void GetOnlineRaceLoadCounts(size_t& loaded_out, size_t& total_out);
void NotifyOnlineRacePreviewReady(uint16_t race_id, bool force_send = false);
bool IsOnlineRacePreviewBarrierWaiting();
void GetOnlineRacePreviewReadyCounts(size_t& ready_out, size_t& total_out);
void NotifyOnlineRaceFinished(uint16_t race_id, uint32_t finish_ms);
bool IsPeerInActiveOnlineRace(uint32_t player_id);

int QuickChatPresetCount();
const char* QuickChatPresetText(int index);
void SendQuickChat(int preset_index);
void SendChatMessage(const std::string& text);
void PushLocalSystemChat(const std::string& text);
void CollectRecentChatMessages(std::vector<ChatMessage>& out, uint64_t max_age_ms = 9000ull);

void SyncConfig(bool enabled, const std::string& server_url, const std::string& username,
                const std::string& room_name);
void ReconnectNow();
void JoinCity(const std::string& city);
void LeaveCity();
void RequestCityStats();
void SendText(const std::string& msg);
void SendBinary(const uint8_t* data, size_t len);

void LogNet(const char* level, const char* subsys, const char* fmt, ...);
void SetCameraMatrices(const float view[16], const float proj[16]);
bool GetCameraEye(float out[3]);
void SetPeerRenderState(uint32_t player_id, bool has_pos, float wx, float wy, float wz, bool occluded);
bool IsBotAuthority();
void SendBotState(uint32_t bot_pid, uint32_t city_id, const float mat34[12], float speed_mps);
void SetPlayerRenderLimit(uint32_t limit);
void SetLocalVehicleInfo(const VehicleAppearance& info);
void PrefetchRoomVehicleManifest(uint32_t city_id, uint32_t wait_ms = 550u);
void CollectKnownPeerVehicles(std::vector<VehicleAppearance>& out);
void TickCruise(bool in_career_cruise, uint32_t city_id, bool has_car,
                const float mat34[12], float yaw, float speed_mps,
                const LocalVehicleKinematics& kin = LocalVehicleKinematics{});
void CollectRemoteArrows(float screen_w, float screen_h, std::vector<RemoteArrow>& out);
void CollectRemoteVehicles(std::vector<RemoteVehicleState>& out);
void NotifyMainMenuEntered(const std::string& server_url, const std::string& username);

bool IsConnected();
State CurrentState();
uint32_t PlayerId();
std::string LocalUserId();
uint32_t OnlineCount();
CityStats CurrentCityStats();
std::string StatusText();
std::string MainMenuStatusText();
bool ConsumeStatusChanged();
void SetServerStatusScreenOpen(bool open);
bool IsServerStatusScreenOpen();
void CopyLocalUserIdToClipboard();
bool WasUserIdRecentlyCopied(uint64_t window_ms = 2500ull);

}  // namespace online
