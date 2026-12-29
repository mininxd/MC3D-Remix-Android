#pragma once

#include <cstdint>

struct X86Context;

namespace game::mods::vehicle {

// Bike nitro capacity bonus granted by mods (e.g. +1 Nitro reward).
void SetBikeNosBonus(int32_t bonus);
int32_t BikeNosBonus();
void ApplyBikeNosBonusToCurrentPlayer();

struct AirState {
    uint32_t vehicle_id = 0;
    bool airborne = false;
    float dt = 0.0f;
    float up_y = 0.0f;
    float rotation[3]{};
    bool nitro_active = false;
    float steer = 0.0f;
    float lean = 0.0f;
    float spin_delta = 0.0f;
    float flip_delta = 0.0f;
    float roll_delta = 0.0f;
    float air_time = 0.0f;
    bool hydraulics_installed = false;
    bool hydraulics_active = false;
    bool has_nos = false;
    bool is_bike = false;
    float speed_kmh = 0.0f;
};
bool GetPlayerAirState(AirState& state);
bool ReadAirborne(uint32_t sim, bool& airborne);
bool SpinAirborne(X86Context& ctx, uint8_t* base, float degrees_per_second);
int AddPlayerNos(int count);
void BeginAirRotationTick();
void ControlAiTricks(X86Context& ctx, uint8_t* base);
bool SetAirRotationScale(float scale);
bool TryRewardBoost(X86Context& ctx, uint8_t* base);

enum class AirControl { None, Spin, Flip };
AirControl ControlAirRotation(X86Context& ctx, uint8_t* base, float scale, float minimum_dps);

enum class AirTrickMode { None, Roll, Flip, RollFlip };
AirTrickMode ControlAirTricks(X86Context& ctx, uint8_t* base, float scale, float minimum_dps);

}  // namespace game::mods::vehicle
