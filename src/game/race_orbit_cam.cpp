#include "game/race_orbit_cam.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "game/mod_player.h"
#include "game/touch_context.h"
#include "kernel/memory.h"

extern "C" void __imp__sub_002CA890(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00357960(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_002C4230(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00138750(X86Context& ctx, uint8_t* base);

namespace game::race_cam {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kMinPitch = -0.28f;          // slight low angle, never clips under road
constexpr float kMaxPitch = 0.95f;           // ~54 deg high angle, never flips overhead
constexpr float kRsYawSpeed = 2.8f;          // rad/s at full Right Analog deflection
constexpr float kRsPitchSpeed = 1.5f;        // rad/s at full Right Analog deflection
constexpr float kRecenterDelaySec = 0.42f;   // brief natural settle before auto-recenter
constexpr float kRecenterRate = 5.2f;        // smooth exponential ease-out back to center
constexpr float kLookBackInRate = 16.0f;     // snappy smooth turn to rear view
constexpr float kLookBackOutRate = 7.5f;     // silky smooth glide back behind car
constexpr float kMinOrbitDist = 1.8f;        // below this (bumper/hood/cockpit), rotate in place
constexpr float kPivotHeight = 0.9f;
constexpr float kGroundClearance = 0.45f;
constexpr float kEpsilonAngle = 0.001f;

float WrapAngle(float a) {
    return std::atan2(std::sin(a), std::cos(a));
}

float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

Vec3 Normalize(const Vec3& v, const Vec3& fallback) {
    const float len_sq = Dot(v, v);
    if (!std::isfinite(len_sq) || len_sq < 1e-8f) return fallback;
    const float inv = 1.0f / std::sqrt(len_sq);
    return {v.x * inv, v.y * inv, v.z * inv};
}

Vec3 RotateY(const Vec3& v, float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

Vec3 RotateAxis(const Vec3& v, const Vec3& axis, float angle) {
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    const float d = Dot(axis, v);
    const Vec3 cr = Cross(axis, v);
    return {
        v.x * c + cr.x * s + axis.x * d * (1.0f - c),
        v.y * c + cr.y * s + axis.y * d * (1.0f - c),
        v.z * c + cr.z * s + axis.z * d * (1.0f - c),
    };
}

bool ReadFloat(uint32_t va, float& out) {
    if (!va || !safe_mem::CanAccess(va, 4u)) return false;
    const uint32_t bits = kernel::R32(va);
    std::memcpy(&out, &bits, 4u);
    return std::isfinite(out);
}

bool ReadMat34(uint32_t va, float mat[12]) {
    if (!va || !safe_mem::CanAccess(va, 48u)) return false;
    for (int i = 0; i < 12; ++i) {
        const uint32_t bits = kernel::R32(va + static_cast<uint32_t>(i * 4));
        std::memcpy(&mat[i], &bits, 4u);
        if (!std::isfinite(mat[i])) return false;
    }
    return true;
}

void WriteMat34(uint32_t va, const float mat[12]) {
    if (!va || !safe_mem::CanAccess(va, 48u)) return;
    for (int i = 0; i < 12; ++i) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &mat[i], 4u);
        kernel::W32(va + static_cast<uint32_t>(i * 4), bits);
    }
}

bool IsActiveRaceDriving() {
    const auto& tel = Telemetry();
    if (static_cast<UiContext>(tel.ui_context.load(std::memory_order_relaxed)) != UiContext::Gameplay) {
        return false;
    }
    if (tel.in_game_pause.load(std::memory_order_relaxed) ||
        tel.in_city_map.load(std::memory_order_relaxed) ||
        tel.in_save_screen.load(std::memory_order_relaxed)) {
        return false;
    }
    return true;
}

OrbitState g_state{};
std::atomic<bool> g_lookback_held{false};
thread_local bool g_in_player_cam_update = false;
thread_local uint32_t g_active_cam_va = 0u;
thread_local float g_active_car_pos[3]{};
thread_local bool g_active_has_car_pos = false;

bool ReadPlayerCarPos(uint32_t cam_mgr_va, float out[3]) {
    if (!cam_mgr_va || !safe_mem::CanAccess(cam_mgr_va + 0x04u, 4u)) return false;
    const uint32_t player = safe_mem::Read32(cam_mgr_va + 0x04u, 0u);
    if (!player || !safe_mem::CanAccess(player + 0x14u, 4u)) return false;
    const uint32_t veh_va = safe_mem::Read32(player + 0x14u, 0u);
    if (!veh_va || !safe_mem::CanAccess(veh_va + 0x1Cu, 4u)) return false;
    const uint32_t veh_mat = safe_mem::Read32(veh_va + 0x1Cu, 0u);
    if (!veh_mat || !safe_mem::CanAccess(veh_mat + 0x10u + 36u, 12u)) return false;
    return ReadFloat(veh_mat + 0x10u + 36u, out[0]) &&
           ReadFloat(veh_mat + 0x10u + 40u, out[1]) &&
           ReadFloat(veh_mat + 0x10u + 44u, out[2]);
}

}  // namespace

void StepOrbitState(OrbitState& st,
                    float dt,
                    bool touch_active,
                    float touch_dyaw,
                    float touch_dpitch,
                    bool rs_active,
                    float rs_x,
                    float rs_y,
                    bool lookback_held) {
    const float safe_dt = std::clamp(dt, 0.001f, 0.05f);

    if (lookback_held) {
        st.lookback_active = true;
        st.from_lookback = true;
        st.idle_timer = 0.0f;
        const float target_yaw = (st.yaw < 0.0f) ? -kPi : kPi;
        const float alpha = 1.0f - std::exp(-kLookBackInRate * safe_dt);
        st.yaw = WrapAngle(st.yaw + WrapAngle(target_yaw - st.yaw) * alpha);
        st.pitch += (0.0f - st.pitch) * alpha;
        return;
    }

    if (st.lookback_active) {
        st.lookback_active = false;
        st.idle_timer = 0.0f;
    }

    if (touch_active || rs_active) {
        st.from_lookback = false;
        st.idle_timer = 0.0f;
        st.yaw = WrapAngle(st.yaw + touch_dyaw - rs_x * kRsYawSpeed * safe_dt);
        st.pitch = std::clamp(st.pitch + touch_dpitch + rs_y * kRsPitchSpeed * safe_dt, kMinPitch, kMaxPitch);
        return;
    }

    if (std::fabs(st.yaw) < kEpsilonAngle && std::fabs(st.pitch) < kEpsilonAngle) {
        st.yaw = 0.0f;
        st.pitch = 0.0f;
        st.from_lookback = false;
        st.idle_timer = 0.0f;
        return;
    }

    st.idle_timer += safe_dt;
    // Releasing LookBack begins smooth recenter immediately; releasing drag/RS pauses briefly first.
    if (st.from_lookback || st.idle_timer >= kRecenterDelaySec) {
        const float rate = st.from_lookback ? kLookBackOutRate : kRecenterRate;
        const float alpha = 1.0f - std::exp(-rate * safe_dt);
        st.yaw = WrapAngle(st.yaw + WrapAngle(0.0f - st.yaw) * alpha);
        st.pitch += (0.0f - st.pitch) * alpha;
        if (std::fabs(st.yaw) < kEpsilonAngle && std::fabs(st.pitch) < kEpsilonAngle) {
            st.yaw = 0.0f;
            st.pitch = 0.0f;
            st.from_lookback = false;
            st.idle_timer = 0.0f;
        }
    }
}

void ApplyOrbitToMat34(float mat[12], const float car_pos[3], float yaw, float pitch) {
    if (std::fabs(yaw) < kEpsilonAngle && std::fabs(pitch) < kEpsilonAngle) return;

    const Vec3 right{mat[0], mat[1], mat[2]};
    const Vec3 up{mat[3], mat[4], mat[5]};
    const Vec3 back{mat[6], mat[7], mat[8]};
    const Vec3 pos{mat[9], mat[10], mat[11]};

    const Vec3 pivot{car_pos[0], car_pos[1] + kPivotHeight, car_pos[2]};
    const Vec3 rel{pos.x - pivot.x, pos.y - pivot.y, pos.z - pivot.z};
    const float dist_sq = Dot(rel, rel);

    const Vec3 right_y = Normalize(RotateY(right, yaw), right);
    const Vec3 up_y = Normalize(RotateY(up, yaw), up);
    const Vec3 back_y = Normalize(RotateY(back, yaw), back);

    // Negative angle around camera-right raises camera above car when pitch > 0.
    Vec3 new_right = Normalize(right_y, right);
    Vec3 new_up = Normalize(RotateAxis(up_y, new_right, -pitch), up_y);
    Vec3 new_back = Normalize(RotateAxis(back_y, new_right, -pitch), back_y);
    Vec3 new_pos = pos;

    if (dist_sq >= kMinOrbitDist * kMinOrbitDist) {
        Vec3 rel_rot = RotateY(rel, yaw);
        rel_rot = RotateAxis(rel_rot, new_right, -pitch);
        new_pos = {pivot.x + rel_rot.x, pivot.y + rel_rot.y, pivot.z + rel_rot.z};

        const float floor_y = car_pos[1] + kGroundClearance;
        if (new_pos.y < floor_y) {
            new_pos.y = floor_y;
            const Vec3 to_cam{new_pos.x - pivot.x, new_pos.y - pivot.y, new_pos.z - pivot.z};
            const Vec3 cand_back = Normalize(to_cam, new_back);
            const Vec3 world_up{0.0f, 1.0f, 0.0f};
            if (std::fabs(Dot(world_up, cand_back)) < 0.99f) {
                new_back = cand_back;
                new_right = Normalize(Cross(world_up, new_back), new_right);
                new_up = Normalize(Cross(new_back, new_right), new_up);
            }
        }
    }

    mat[0] = new_right.x; mat[1] = new_right.y; mat[2] = new_right.z;
    mat[3] = new_up.x;    mat[4] = new_up.y;    mat[5] = new_up.z;
    mat[6] = new_back.x;  mat[7] = new_back.y;  mat[8] = new_back.z;
    mat[9] = new_pos.x;   mat[10] = new_pos.y;  mat[11] = new_pos.z;
}

void Reset() {
    g_state = {};
    g_lookback_held.store(false, std::memory_order_relaxed);
    g_in_player_cam_update = false;
    g_active_cam_va = 0u;
    g_active_has_car_pos = false;
    ResetRaceTouchOrbit();
}

void BeginPlayerCameraUpdate(uint32_t cam_mgr_va, const uint8_t* /*base*/) {
    g_in_player_cam_update = true;
    g_active_cam_va = 0u;
    g_active_has_car_pos = false;

    if (!IsActiveRaceDriving() || !cam_mgr_va) {
        Reset();
        g_in_player_cam_update = true;
        return;
    }

    // Do not orbit while MC3's Pause Camera mode is active.
    if (safe_mem::Read8(cam_mgr_va + 0x68u, 0u) != 0u) {
        Reset();
        g_in_player_cam_update = true;
        return;
    }

    if (mods::player::OnFoot()) {
        g_state = {};
        return;
    }

    float dt = 1.0f / 60.0f;
    (void)ReadFloat(0x004B2D70u, dt);

    float dyaw = 0.0f;
    float dpitch = 0.0f;
    (void)ConsumeRaceTouchOrbit(dyaw, dpitch);
    const auto& tel = Telemetry();
    const bool touch_active = tel.race_orbit_touching.load(std::memory_order_relaxed);
    const bool rs_active = tel.race_orbit_rs_active.load(std::memory_order_relaxed);
    const float rs_x = tel.race_orbit_rs_x.load(std::memory_order_relaxed);
    const float rs_y = tel.race_orbit_rs_y.load(std::memory_order_relaxed);
    const bool lookback = g_lookback_held.load(std::memory_order_relaxed);
    if (lookback) {
        // Native LookBack (action 0x0A) takes priority: suspend orbit override cleanly so Back Camera looks straight behind.
        g_state = {};
        ResetRaceTouchOrbit();
        return;
    }

    StepOrbitState(g_state, dt, touch_active, dyaw, dpitch, rs_active, rs_x, rs_y, false);

    if (std::fabs(g_state.yaw) >= kEpsilonAngle || std::fabs(g_state.pitch) >= kEpsilonAngle) {
        const uint32_t cam_view = safe_mem::Read32(cam_mgr_va + 0x0Cu, 0u);
        const uint32_t cam_va = cam_view ? safe_mem::Read32(cam_view + 0x2Cu, 0u) : 0u;
        if (cam_va != 0u && ReadPlayerCarPos(cam_mgr_va, g_active_car_pos)) {
            g_active_cam_va = cam_va;
            g_active_has_car_pos = true;
        }
    }
}

void EndPlayerCameraUpdate() {
    g_in_player_cam_update = false;
    g_active_cam_va = 0u;
    g_active_has_car_pos = false;
}

}  // namespace game::race_cam

// Observe ioMapper::GetAction(uint32_t action) (__thiscall float ret 0x04) for LOOKBACK (0x0A)
// without overriding X87_ST(0), keeping native Back Camera button/trigger 100% functional.
extern "C" void sub_002CA890(X86Context& ctx, uint8_t* base) {
    const uint32_t action = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    __imp__sub_002CA890(ctx, base);
    if (action == 0x0Au) {
        const double val = X87_ST(0);
        game::race_cam::g_lookback_held.store(val > 0.25, std::memory_order_relaxed);
    }
}

// Apply temporary orbit transform to the player camera's Matrix34 right before gfxCamera::Update()
// recomputes the D3D view matrix, frustum, skybox, and reflections; restore immediately after so
// MC3's native chase-camera spring/damping physics never get feedback-polluted.
extern "C" void sub_00357960(X86Context& ctx, uint8_t* base) {
    const uint32_t cam_va = ctx.ecx;
    if (!game::race_cam::g_in_player_cam_update || !game::race_cam::g_active_has_car_pos ||
        cam_va == 0u || cam_va != game::race_cam::g_active_cam_va) {
        __imp__sub_00357960(ctx, base);
        return;
    }

    float saved_mat[12]{};
    float orbited_mat[12]{};
    if (!game::race_cam::ReadMat34(cam_va + 0x0Cu, saved_mat)) {
        __imp__sub_00357960(ctx, base);
        return;
    }
    std::memcpy(orbited_mat, saved_mat, sizeof(saved_mat));
    game::race_cam::ApplyOrbitToMat34(orbited_mat, game::race_cam::g_active_car_pos,
                                      game::race_cam::g_state.yaw, game::race_cam::g_state.pitch);
    game::race_cam::WriteMat34(cam_va + 0x0Cu, orbited_mat);
    __imp__sub_00357960(ctx, base);
    game::race_cam::WriteMat34(cam_va + 0x0Cu, saved_mat);
}

// City visibility and rendering cache the matrix returned by mcPlayerCamera separately
// from camView's projection setup. Both must use the same pose after chase-camera physics.
extern "C" void sub_002C4230(X86Context& ctx, uint8_t* base) {
    const uint32_t manager = ctx.ecx;
    __imp__sub_002C4230(ctx, base);
    if (const auto matrix = game::mods::player::CameraForView(manager, 0)) ctx.eax = matrix;
}

extern "C" void sub_00138750(X86Context& ctx, uint8_t* base) {
    const auto matrix = game::mods::player::CameraForView(0, ctx.ecx);
    const auto cam = matrix ? game::safe_mem::Read32(ctx.ecx + 0x2Cu) : 0;
    float saved[12], pose[12];
    if (!cam || !game::race_cam::ReadMat34(cam + 0x0Cu, saved) ||
        !game::race_cam::ReadMat34(matrix, pose)) {
        __imp__sub_00138750(ctx, base);
        return;
    }
    game::race_cam::WriteMat34(cam + 0x0Cu, pose);
    __imp__sub_00138750(ctx, base);
    game::race_cam::WriteMat34(cam + 0x0Cu, saved);
}
