#include "game/mod_vehicle.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "app/app.h"
#include "common/online_client.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_air_control.h"
#include "game/touch_context.h"

X86_EXTERN_FUNC(sub_00344350);
X86_EXTERN_FUNC(__imp__sub_00344350);
X86_EXTERN_FUNC(sub_00128E50);
X86_EXTERN_FUNC(sub_002A37B0);
X86_EXTERN_FUNC(__imp__sub_00128BE0);
X86_EXTERN_FUNC(__imp__sub_00128C20);

namespace game::mods::vehicle {

static std::atomic<int32_t> g_bike_nos_bonus{0};

void SetBikeNosBonus(int32_t bonus) {
    g_bike_nos_bonus.store(std::clamp(bonus, 0, 10), std::memory_order_relaxed);
}

int32_t BikeNosBonus() {
    return g_bike_nos_bonus.load(std::memory_order_relaxed);
}

// Both rigid-body integrators pass a world-space axis-angle vector to 0x344350.
// Keep input scaling out of stored angular velocity and momentum.
struct AirRotationStep {
    uint32_t ics = 0;
    float scale = 1.0f;
    float delta[3]{};
};
struct Pose {
    uint32_t ics = 0;
    float right[3]{}, up[3]{}, back[3]{};
    AirControl control = AirControl::None;
    AirRate command{};
    float added_rate = 0.0f;
};
constexpr float kVertical[] = {0.0f, 1.0f, 0.0f};
static thread_local Pose pose, previous_pose;
static thread_local AirRotationStep air_step, previous_air_step;

static float Dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

// A Lua tick adds rotation immediately, before the next physics step. Torque
// and damping can then change the rate. Reconcile only the commanded component
// for the two native integrators, leaving direct calls and other bodies alone.
static bool AdjustIntegratedTurn(const X86Context& ctx, float delta[3]) {
    if (pose.control == AirControl::None || pose.ics != air_step.ics) return false;
    const auto ret = safe_mem::Read32(ctx.esp);
    const float dt = RotationStepSeconds(ret, ctx, safe_mem::ReadF32(0x004B2D48u));
    if (!(dt > 0.0f && dt <= 0.25f)) return false;
    const float* axis = pose.control == AirControl::Spin ? kVertical : pose.right;
    // The alternate step also includes a contact correction from ICS +0xC8.
    // Leave it intact and adjust just the angular velocity term.
    float omega[3];
    std::memcpy(omega, kernel::HostPtr(pose.ics + 0x50u), sizeof(omega));
    const float native = Dot(axis, omega);
    const float change = (pose.command.Target(native) - native - pose.added_rate) * dt;
    if (!std::isfinite(change) || std::abs(change) < 1e-7f) return false;
    for (int i = 0; i < 3; ++i) delta[i] += axis[i] * change;
    return true;
}

void BeginAirRotationTick() {
    previous_pose = pose;
    pose = {};
    previous_air_step = air_step;
    air_step = {};
}

}  // namespace game::mods::vehicle

X86_FUNC(sub_00344350) {
    auto& step = game::mods::vehicle::air_step;
    if (!step.ics || ctx.ecx != step.ics) {
        __imp__sub_00344350(ctx, base);
        return;
    }
    const uint32_t axis = game::safe_mem::Read32(ctx.esp + 4u);
    if (!game::safe_mem::CanAccess(axis, 12u)) {
        __imp__sub_00344350(ctx, base);
        return;
    }
    float original[3];
    std::memcpy(original, base + axis, sizeof(original));
    const float scale = game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed) ? step.scale : 1.0f;
    float delta[3];
    for (int i = 0; i < 3; ++i) {
        delta[i] = original[i] * scale;
        if (!std::isfinite(delta[i])) {
            __imp__sub_00344350(ctx, base);
            return;
        }
    }
    const bool changed = scale != 1.0f || game::mods::vehicle::AdjustIntegratedTurn(ctx, delta);
    if (changed) std::memcpy(base + axis, delta, sizeof(delta));
    __imp__sub_00344350(ctx, base);
    if (changed) std::memcpy(base + axis, original, sizeof(original));
    for (int i = 0; i < 3; ++i) step.delta[i] += delta[i];
}

namespace {

bool IsLocalPlayerBikeAndGetNitro(uint32_t& out_nitro_va) {
    out_nitro_va = 0u;
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    const uint32_t player_car = car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
    if (!player_car) return false;
    const uint32_t veh_p14 = game::safe_mem::Read32(player_car + 0x14u, 0u);
    const uint32_t veh_p4c = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x4Cu, 0u) : 0u;
    const uint32_t veh_p08 = veh_p4c ? game::safe_mem::Read32(veh_p4c + 0x08u, 0u) : 0u;
    const bool is_bike = (veh_p08 != 0u) && (game::safe_mem::Read32(veh_p08 + 0x3808u, 0u) == 2u);
    if (!is_bike) return false;
    const uint32_t veh_phys = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t nitro = veh_phys ? game::safe_mem::Read32(veh_phys + 0x180u, 0u) : 0u;
    if (!nitro || !game::safe_mem::CanAccess(nitro + 0x04u, 0x14u)) return false;
    out_nitro_va = nitro;
    return true;
}

void EnsureNitroCapacity(uint32_t nitro, int desired, bool reset_max) {
    if (static_cast<int16_t>(kernel::R16(nitro + 0x10u)) < desired) {
        kernel::W16(nitro + 0x10u, static_cast<uint16_t>(desired));
    }
    if (reset_max || static_cast<int16_t>(kernel::R16(nitro + 0x0Eu)) < desired) {
        kernel::W16(nitro + 0x0Eu, static_cast<uint16_t>(desired));
    }
}

void ApplyBikeNitroBonusToStruct(uint32_t nitro, int32_t bonus, bool reset_max, bool refill_cur) {
    if (bonus <= 0 || !nitro || !game::safe_mem::CanAccess(nitro + 0x04u, 0x18u)) return;
    const uint32_t stock_ptr = game::safe_mem::Read32(nitro + 0x04u, 0u);
    const int32_t stock_nos = (stock_ptr && game::safe_mem::CanAccess(stock_ptr, 2u))
                                  ? std::max<int32_t>(0, static_cast<int16_t>(kernel::R16(stock_ptr)))
                                  : 0;
    const int32_t cap_nos = std::max<int32_t>(0, static_cast<int16_t>(kernel::R16(nitro + 0x10u)));
    const int32_t base_nos = (cap_nos > 0) ? std::min(stock_nos, cap_nos) : stock_nos;
    const int32_t desired = std::clamp(base_nos + bonus, 1, 10);
    const int16_t cur_max = static_cast<int16_t>(kernel::R16(nitro + 0x0Eu));
    const int16_t cur_nos = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
    const bool max_increased = (cur_max < desired);
    EnsureNitroCapacity(nitro, desired, reset_max);
    if (reset_max || refill_cur) {
        if (cur_nos < desired) kernel::W16(nitro + 0x12u, static_cast<uint16_t>(desired));
    } else if (max_increased) {
        const int32_t added = std::max<int32_t>(1, desired - std::max<int32_t>(0, cur_max));
        const int32_t next_nos = std::min<int32_t>(desired, std::max<int32_t>(0, cur_nos) + added);
        kernel::W16(nitro + 0x12u, static_cast<uint16_t>(next_nos));
    }
}

}  // namespace

// Modding SDK Bike +N Nitro hooks: vehNitro::Reset (sub_00128BE0) & vehNitro::Refill (sub_00128C20).
X86_FUNC(sub_00128BE0) {
    const uint32_t nitro = ctx.ecx;
    __imp__sub_00128BE0(ctx, base);
    const int32_t bonus = game::mods::vehicle::BikeNosBonus();
    uint32_t player_nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(player_nitro) && player_nitro == nitro) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, true, true);
    }
}

X86_FUNC(sub_00128C20) {
    const uint32_t nitro = ctx.ecx;
    __imp__sub_00128C20(ctx, base);
    const int32_t bonus = game::mods::vehicle::BikeNosBonus();
    uint32_t player_nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(player_nitro) && player_nitro == nitro) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, false, true);
    }
}

namespace game::mods::vehicle {

static uint32_t LocalDrivingSim() {
    const auto& tel = game::Telemetry();
    if (static_cast<UiContext>(tel.ui_context.load()) != UiContext::Gameplay ||
        tel.in_game_pause || tel.in_city_map || tel.in_save_screen || tel.race_intro || tel.race_countdown ||
        app::MenuOpen() || cheats::IsNativeReplayPlaybackActive() || cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession()) {
        return 0u;
    }
    const uint32_t mgr = safe_mem::Read32(0x00558814u);
    const uint32_t player = mgr ? safe_mem::Read32(mgr + 8u) : 0u;
    const uint32_t car = player ? safe_mem::Read32(player + 0x14u) : 0u;
    const uint32_t sim = car ? safe_mem::Read32(car + 8u) : 0u;
    return sim && safe_mem::CanAccess(sim, 0x184u) && safe_mem::Read32(sim + 4u) == car ? sim : 0u;
}

// Keep one pre-control sample per tick, even if several Lua listeners read it.
// Right stays fixed during a flip, including when the car is upside down.
static bool SamplePose(uint32_t ics, AirState& state) {
    if (pose.ics != ics) {
        Pose sample{ics};
        std::memcpy(sample.right, kernel::HostPtr(ics + 0x5Cu), sizeof(sample.right));
        std::memcpy(sample.up, kernel::HostPtr(ics + 0x68u), sizeof(sample.up));
        std::memcpy(sample.back, kernel::HostPtr(ics + 0x74u), sizeof(sample.back));
        for (const float* v : {sample.right, sample.up, sample.back}) {
            const float norm = Dot(v, v);
            if (!(norm > 0.8f && norm < 1.2f)) return false;
        }
        pose = sample;
    }
    if (previous_pose.ics != ics) return true;
    const auto* a = previous_pose.right;
    const auto* b = pose.right;
    if (std::abs(a[1]) < 0.95f && std::abs(b[1]) < 0.95f) {
        state.spin_delta = std::atan2(a[2] * b[0] - a[0] * b[2], a[0] * b[0] + a[2] * b[2]);
    }
    state.flip_delta = std::atan2(Dot(pose.up, previous_pose.back), Dot(pose.up, previous_pose.up));
    return true;
}

bool GetPlayerAirState(AirState& state) {
    const uint32_t sim = LocalDrivingSim();
    if (!sim) return false;
    const uint32_t count = safe_mem::Read32(sim + 0x18u);
    const uint32_t wheels = safe_mem::Read32(sim + 0x1Cu);
    if (count < 2u || count > 8u || !safe_mem::CanAccess(wheels, count * 4u)) return false;
    bool airborne = true;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t wheel = safe_mem::Read32(wheels + i * 4u);
        // Wheel probes set +0xA0 on intersection (0xA4720/0xA5561); suspension
        // rejects back-facing hits and zero load at 0xA7DAA and 0xA862B.
        if (!safe_mem::CanAccess(wheel, 0xA1u)) return false;
        const uint8_t hit = safe_mem::Read8(wheel + 0xA0u, 0xFFu);
        if (hit > 1u) return false;
        if (hit) airborne = false;
    }
    const uint32_t collider = safe_mem::Read32(sim + 0x68u);
    const uint32_t ics = collider ? safe_mem::Read32(collider + 0x10u) : 0u;
    if (!safe_mem::CanAccess(ics, 0x1A4u)) return false;
    const float up_y = safe_mem::ReadF32(ics + 0x6Cu);
    const float dt = safe_mem::ReadF32(0x004B2D48u);
    if (!std::isfinite(up_y) || std::abs(up_y) > 1.01f || !(dt > 0.0f && dt <= 0.25f)) return false;
    state = {sim, airborne, dt, up_y};
    if (!SamplePose(ics, state)) return false;
    const auto& input = game::Telemetry();
    state.steer = input.steer_axis.load(std::memory_order_relaxed);
    state.lean = input.lean_axis.load(std::memory_order_relaxed);
    // vehCarSim increments this counter at 0x123D08 and resets it on contact.
    const float time = safe_mem::ReadF32(sim + 0x154u);
    if (airborne && std::isfinite(time)) state.air_time = std::max(0.0f, time);
    if (previous_air_step.ics == ics) {
        std::copy_n(previous_air_step.delta, 3, state.rotation);
    }
    const uint32_t nitro = safe_mem::Read32(sim + 0x180u);
    state.nitro_active = nitro && safe_mem::Read8(nitro + 0x20u) != 0u;
    return true;
}

static bool Turn(X86Context& caller, uint8_t* base, uint32_t sim, const float axis[3], float radians) {
    if (!base || !std::isfinite(radians) || radians == 0.0f) return false;
    const uint32_t collider = safe_mem::Read32(sim + 0x68u);
    const uint32_t ics = safe_mem::Read32(collider + 0x10u);
    const uint32_t mat = safe_mem::Read32(collider + 0x14u);
    const uint32_t bound = safe_mem::Read32(collider + 0x0Cu);
    const uint32_t vtable = safe_mem::Read32(ics);
    if (ics != pose.ics || !safe_mem::CanAccess(mat, 48u) || (bound && !safe_mem::CanAccess(bound, 0x38u)) ||
        !safe_mem::CanAccess(vtable, 0x4Cu) || !safe_mem::Read32(vtable + 0x48u)) return false;

    X86Context ctx = caller;
    if (ctx.esp < 4224u) return false;
    const uint32_t vector = (ctx.esp - 128u) & ~0xFu;
    if (!safe_mem::CanAccess(vector - 4096u, 4108u)) return false;
    const float delta[] = {axis[0] * radians, axis[1] * radians, axis[2] * radians};
    std::memcpy(base + vector, delta, sizeof(delta));
    ctx.esp = vector;
    ctx.ecx = ics;
    X86_PUSH32(vector);
    X86_PUSH32(0u);
    sub_00344350(ctx, base);
    ctx.ecx = collider;
    X86_PUSH32(0u);
    sub_002A37B0(ctx, base);
    return true;
}

bool SpinAirborne(X86Context& caller, uint8_t* base, float degrees_per_second) {
    AirState state;
    if (!std::isfinite(degrees_per_second) || !GetPlayerAirState(state) || !state.airborne) return false;
    const float radians = std::clamp(degrees_per_second, -1440.0f, 1440.0f) * state.dt * kRadians;
    return Turn(caller, base, state.vehicle_id, kVertical, radians);
}

AirControl ControlAirRotation(X86Context& caller, uint8_t* base, float scale, float minimum_dps) {
    AirState state;
    if (!base || !std::isfinite(scale) || !std::isfinite(minimum_dps) ||
        !game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed) ||
        !GetPlayerAirState(state) || !state.airborne) return AirControl::None;
    if (pose.control != AirControl::None) return pose.control;
    if (!std::isfinite(state.steer) || !std::isfinite(state.lean)) return AirControl::None;

    // Car 0x126FED/0x127008 and bike 0x12E615/0x12E62E use yaw and pitch.
    // Keep the previous axis near a diagonal to avoid oscillating between tricks.
    const float x = std::abs(state.steer), y = std::abs(state.lean);
    if (std::max(x, y) < 0.15f) return AirControl::None;
    bool spin = x >= y;
    if (previous_pose.ics == pose.ics && previous_pose.control != AirControl::None &&
        std::min(x, y) >= 0.15f && std::abs(x - y) < 0.08f) {
        spin = previous_pose.control == AirControl::Spin;
    }
    const float input = spin ? state.steer : state.lean;
    const float* axis = spin ? kVertical : pose.right;
    float omega[3];
    std::memcpy(omega, base + pose.ics + 0x50u, sizeof(omega));
    const float rate = Dot(axis, omega);
    if (!std::isfinite(rate)) return AirControl::None;
    const auto command = AirRate::FromInput(input, scale, minimum_dps, state.dt);
    const float added_rate = command.Target(rate) - rate;
    const float correction = added_rate * state.dt;
    // Include the immediate turn in the reported per-tick rotation as well.
    const auto saved = air_step;
    if (air_step.ics != pose.ics) air_step = {pose.ics};
    air_step.scale = 1.0f;
    if (std::abs(correction) > 1e-6f && !Turn(caller, base, state.vehicle_id, axis, correction)) {
        air_step = saved;
        return AirControl::None;
    }
    pose.command = command;
    pose.added_rate = added_rate;
    pose.control = spin ? AirControl::Spin : AirControl::Flip;
    return pose.control;
}

bool SetAirRotationScale(float scale) {
    AirState state;
    if (!std::isfinite(scale) || !GetPlayerAirState(state) || !state.airborne) return false;
    const uint32_t collider = safe_mem::Read32(state.vehicle_id + 0x68u);
    air_step.ics = safe_mem::Read32(collider + 0x10u);
    air_step.scale = pose.control == AirControl::None ? std::clamp(scale, 1.0f, 3.0f) : 1.0f;
    return air_step.ics != 0u;
}

bool TryRewardBoost(X86Context& caller, uint8_t* base) {
    if (!base || caller.esp < 4224u) return false;
    const uint32_t sim = LocalDrivingSim();
    const uint32_t nitro = sim ? safe_mem::Read32(sim + 0x180u) : 0u;
    if (!safe_mem::CanAccess(nitro, 0x28u) || safe_mem::Read8(nitro + 0x20u) ||
        safe_mem::Read32(nitro + 8u) != safe_mem::Read32(sim + 4u) ||
        !safe_mem::CanAccess(safe_mem::Read32(nitro + 4u), 2u)) return false;
    const uint16_t current = kernel::R16(nitro + 0x12u);
    if (current >= 0x7FFFu) return false;
    X86Context ctx = caller;
    ctx.esp = (ctx.esp - 128u) & ~0xFu;
    if (!safe_mem::CanAccess(ctx.esp - 4096u, 4096u)) return false;
    // The normal activation checks eligibility and consumes one bottle on success.
    // Supply that bottle only for this call, including when activation is denied.
    ctx.ecx = nitro;
    X86_PUSH32(0u);
    kernel::W16(nitro + 0x12u, current + 1u);
    sub_00128E50(ctx, base);
    kernel::W16(nitro + 0x12u, current);
    return safe_mem::Read8(nitro + 0x20u) != 0u;
}

int AddPlayerNos(int count) {
    const uint32_t sim = LocalDrivingSim();
    const uint32_t nitro = sim ? safe_mem::Read32(sim + 0x180u) : 0u;
    if (count <= 0 || !safe_mem::CanAccess(nitro, 0x14u) ||
        !safe_mem::CanAccess(safe_mem::Read32(nitro + 4u), 2u)) return 0;
    const int current = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
    if (current < 0 || current >= 10) return 0;
    const int added = std::min(count, 10 - current);
    EnsureNitroCapacity(nitro, current + added, false);
    kernel::W16(nitro + 0x12u, static_cast<uint16_t>(current + added));
    return added;
}

void ApplyBikeNosBonusToCurrentPlayer() {
    const int32_t bonus = BikeNosBonus();
    uint32_t nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(nitro)) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, false, false);
    }
}

}  // namespace game::mods::vehicle
