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

struct RemoteVehicleState {
    uint32_t player_id = 0;
    uint32_t city_id = 0;
    float mat34[12]{};  // AGE Matrix34: a[3], b[3], c[3], d[3] (pos = d)
    float speed_mps = 0.0f;
    std::string nickname;
    int bot_mode = -1;  // -1 = real player, 0 = stationary bot (--bot), 1 = autobot (--autobot)
};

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
void TickCruise(bool in_career_cruise, uint32_t city_id, bool has_car,
                const float mat34[12], float yaw, float speed_mps);
void CollectRemoteArrows(float screen_w, float screen_h, std::vector<RemoteArrow>& out);
void CollectRemoteVehicles(std::vector<RemoteVehicleState>& out);

bool IsConnected();
State CurrentState();
uint32_t PlayerId();
uint32_t OnlineCount();
CityStats CurrentCityStats();
std::string StatusText();
std::string MainMenuStatusText();
bool ConsumeStatusChanged();
void SetServerStatusScreenOpen(bool open);
bool IsServerStatusScreenOpen();

}  // namespace online
