#pragma once

#include <cstdint>
#include <string>

struct lua_State;

namespace game::mods::player {

struct Input {
    float steer = 0, forward = 0;
    bool gas = false, brake = false, handbrake = false, look_back = false;
    bool camera = false, flash = false;
    float throttle = 0, brake_pressure = 0;
};

void Register(lua_State* L, const std::string& folder, const std::string& dir);
void BeginTick();
void EndTick();
void Clear();
void Capture(Input input);
bool Active();
bool ReplacingEngine(uint32_t sound);
bool ReplacingTrafficEngine(uint32_t ambient);
bool OnFoot();
bool DrivingBike(bool native_bike);
bool DrivingProfiledCar();
bool HasDriveRotation(uint32_t ics);
bool AdjustDriveRotation(uint32_t ics, float seconds, float delta[3]);
bool PausedView();
bool RadioMuted();
bool HideVehicle(uint32_t car);
bool ParkedFrame(uint32_t car, float* matrix);
bool Camera(float* matrix);
float CameraZoom();
uint32_t CameraForView(uint32_t manager, uint32_t view);
bool OwnsTraffic(uint32_t ambient);
bool HeldPedestrian(uint32_t address);
bool HasHiddenVehicle();
bool IgnoreCollision(uint32_t inst_a, uint32_t inst_b);
bool IgnoreProbe(uint32_t exclude, uint32_t candidate);
void Cancel(const std::string& folder);

}  // namespace game::mods::player
