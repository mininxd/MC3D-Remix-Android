#pragma once
// Modular MC3-Native Online Remote Vehicle Sync, Smoke Hygiene & Visibility Culling Protection.
//
// Modeled directly on Rockstar San Diego's native mcPlayer::ReconcileRemoteNetCar (sub_002C0540)
// and tuning table (sub_001B3A80) in default.xbe:
//  1. Physics-cooperative reconciliation: nearby bound remote cars keep real vehCarSim + phCollider
//     + vehWheel ground physics running on their streamed remote inputs, while drifting position,
//     velocity, and orientation are smoothly reconciled via Quaternion SLERP and committed through
//     MC3's native phCollider::SetMatrix (sub_002A35A0) and phInertialCS::SetVel (sub_003432B0).
//  2. Smoke hygiene: avoids phantom wheel-slip tire smoke and spurious upward engine smoke when
//     reconciling remote cars.
//  3. Visibility / culling protection: immediately mirrors live transforms into vehCarModel
//     (+0xA0..+0xCC) and overrides false-positive software box occlusion ([vehCarModel + vp*4 + 0x40])
//     from sub_000FB880 -> sub_001A49C0 for bound remote players within render distance.

#include <cstdint>

#include "common/online_client.h"

struct X86Context;

namespace game {
namespace online_net_sync {

// Maximum camera distance (meters) where bound remote cars run live cooperative wheel/collider physics.
// Beyond this range, cars sleep wheel physics (saving CPU) and use smooth kinematic SLERP placement.
constexpr float kCooperativePhysicsMaxDist = 180.0f;

// Maximum camera distance (meters) where false-positive software occlusion culling (sub_000FB880)
// is overridden so visible remote players never randomly vanish behind curb/bridge occluders.
constexpr float kAntiCullOverrideMaxDist = 350.0f;

struct ReconcileParams {
    uint32_t veh_car_va = 0u;
    uint32_t veh_mat_va = 0u;
    const online::RemoteVehicleState* peer = nullptr;
    float dt = 1.0f / 60.0f;
    bool cooperative_physics = true;  // true = live phCollider + Rockstar sub_002C0540 reconciliation
};

// Mirrors a live 3x4 transform into vehCarModel (+0xA0..+0xCC) and clears the hidden byte (+0x26D)
// so cityLevel (sub_0009ECE0) and vehCarModel::UpdateVisibility (sub_000FB880) never read stale coords.
void SyncVehCarModelMatrix(uint32_t veh_car_va, const float mat34[12]);

// Forces [vehCarModel + vp_idx*4 + 0x40] = 1 and [vehCarModel + 0x26D] = 0 for a bound remote car.
void ForceVehCarModelVisible(uint32_t veh_model_va, uint32_t vp_idx);

// Commits transform & velocity into MC3 using native phCollider::SetMatrix (sub_002A35A0),
// phInertialCS::SetVel (sub_003432B0), and SyncVehCarModelMatrix.
void CommitTransformNative(X86Context& ctx, uint8_t* base,
                           uint32_t veh_car_va, uint32_t veh_mat_va,
                           const float mat34[12], const float vel[3],
                           float yaw_rate, bool damp_pitch_roll);

// Reconciles a bound remote vehCar toward the dead-reckoned network snapshot using Quaternion SLERP
// and Rockstar-native position/velocity spring correction, then commits via CommitTransformNative.
// Updates out_mat34[12] and out_vel[3] with the committed world transform & velocity.
void ReconcileRemoteVehCar(X86Context& ctx, uint8_t* base,
                           const ReconcileParams& params,
                           float out_mat34[12], float out_vel[3],
                           bool& io_initialized);

// Registers the set of currently visible remote player/bot vehCarModel pointers (<= 350m from camera)
// so sub_000FB880 keeps them visible across aggressive city occlusion sectors.
void SetAntiCullModels(const uint32_t* models, size_t count);

// Prevents phantom wheel-slip tire smoke and false singleplayer engine-smoke accumulation on remote cars.
// Returns true if damage was clamped back down to clean state.
bool SanitizeRemoteSmokeState(uint32_t veh_car_va,
                              bool burnout_on, bool handbrake_on,
                              bool braking_on, bool wrecked_on,
                              float damage_norm);

}  // namespace online_net_sync
}  // namespace game
