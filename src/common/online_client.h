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

struct RemoteArrow {
    uint32_t player_id = 0;
    float screen_x = 0.0f;
    float screen_y = 0.0f;
    float size_px = 18.0f;
    float distance_m = 0.0f;
};

void SyncConfig(bool enabled, const std::string& server_url, const std::string& username);
void ReconnectNow();
void JoinCity(const std::string& city);
void LeaveCity();
void SendText(const std::string& msg);
void SendBinary(const uint8_t* data, size_t len);

void LogNet(const char* level, const char* subsys, const char* fmt, ...);
void SetCameraMatrices(const float view[16], const float proj[16]);
void TickCruise(bool in_career_cruise, uint32_t city_id, bool has_car,
                float px, float py, float pz, float yaw, float speed_mps);
void CollectRemoteArrows(float screen_w, float screen_h, std::vector<RemoteArrow>& out);

bool IsConnected();
State CurrentState();
uint32_t PlayerId();
uint32_t OnlineCount();
std::string StatusText();
bool ConsumeStatusChanged();

}  // namespace online
