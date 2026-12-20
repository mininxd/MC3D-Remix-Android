#pragma once

#include <cstdint>

namespace game::race_cam {

// Called around __imp__sub_002C79E0 (mcPlayerCamera::Update) during active driving.
// Advances touch/Right-Analog orbit, smooth LookBack transition, and automatic smooth recenter.
void BeginPlayerCameraUpdate(uint32_t cam_mgr_va, const uint8_t* base);
void EndPlayerCameraUpdate();

// Reset orbit/lookback state immediately (e.g. entering Pause Live camera or leaving Gameplay).
void Reset();

// Exposed math helpers for host unit testing.
struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct OrbitState {
    float yaw = 0.0f;
    float pitch = 0.0f;
    float idle_timer = 0.0f;
    bool lookback_active = false;
    bool from_lookback = false;
};

void StepOrbitState(OrbitState& st,
                    float dt,
                    bool touch_active,
                    float touch_dyaw,
                    float touch_dpitch,
                    bool rs_active,
                    float rs_x,
                    float rs_y,
                    bool lookback_held);

void ApplyOrbitToMat34(float mat[12], const float car_pos[3], float yaw, float pitch);

}  // namespace game::race_cam
