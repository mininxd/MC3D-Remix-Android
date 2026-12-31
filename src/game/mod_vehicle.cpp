#include "game/mod_vehicle.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>

#include "app/app.h"
#include "common/online_client.h"
#include "cpu/x86_ops.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_air_control.h"
#include "game/mod_cars.h"
#include "game/mod_player.h"
#include "game/touch_context.h"

X86_EXTERN_FUNC(__imp__sub_003423D0);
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
struct AxisCommand {
    AirRate rate{};
    float added_rate = 0.0f;
};
constexpr float kVertical[] = {0.0f, 1.0f, 0.0f};
struct Pose : AirBasis {
    uint32_t ics = 0;
    AirControl control = AirControl::None;
    AirTrickMode trick = AirTrickMode::None;
    AxisCommand steer{}, lean{};

    bool Commanded() const { return control != AirControl::None || trick != AirTrickMode::None; }
    bool Rolling() const { return trick == AirTrickMode::Roll || trick == AirTrickMode::RollFlip; }
    bool Flipping() const {
        return control == AirControl::Flip || trick == AirTrickMode::Flip || trick == AirTrickMode::RollFlip;
    }
    const float* SteeringAxis() const {
        if (control == AirControl::Spin) return kVertical;
        return Rolling() ? back : nullptr;
    }
};
static thread_local Pose pose, previous_pose;
static thread_local AirRotationStep air_step, previous_air_step;

// A Lua tick adds rotation immediately, before the next physics step. Torque
// and damping can then change the rate. Reconcile only the commanded component
// for the two native integrators, leaving direct calls and other bodies alone.
static bool AdjustIntegratedTurn(const X86Context& ctx, float delta[3]) {
    if (!pose.Commanded() || pose.ics != air_step.ics) return false;
    const auto ret = safe_mem::Read32(ctx.esp);
    const float dt = RotationStepSeconds(ret, ctx, safe_mem::ReadF32(0x004B2D48u));
    if (!(dt > 0.0f && dt <= 0.25f)) return false;
    float omega[3];
    std::memcpy(omega, kernel::HostPtr(pose.ics + 0x50u), sizeof(omega));
    bool changed = false;
    auto apply = [&](const float axis[3], const AxisCommand& command) {
        const float native = Dot(axis, omega);
        const float change = (command.rate.Target(native) - native - command.added_rate) * dt;
        if (!std::isfinite(change) || std::abs(change) < 1e-7f) return;
        for (int i = 0; i < 3; ++i) delta[i] += axis[i] * change;
        changed = true;
    };
    // The alternate step also includes a contact correction from ICS +0xC8.
    // Leave it intact and adjust just the angular velocity terms.
    if (const auto* axis = pose.SteeringAxis()) apply(axis, pose.steer);
    if (pose.Flipping()) apply(pose.right, pose.lean);
    return changed;
}

struct AiRacer {
    uint32_t sim = 0;
    uint32_t ics = 0;
    AiAirTrick trick{};
};
struct AiField {
    uint32_t timer = 0, event = 0, entries = 0, count = 0;
    bool updated = false;
    std::array<AiRacer, 32> racers{};
};
static thread_local AiField ai;

void BeginAirRotationTick() {
    // A listener must opt in every tick, including after a mod reload.
    if (!ai.updated && ai.timer) ai = {};
    ai.updated = false;
    previous_pose = pose;
    pose = {};
    previous_air_step = air_step;
    air_step = {};
}

}  // namespace game::mods::vehicle

X86_FUNC(sub_003423D0) {
    // Only replace Weight Transfer steering torque on the rolling car or bike.
    const auto& pose = game::mods::vehicle::pose;
    if (pose.Rolling() && ctx.ecx == pose.ics) {
        const auto pc = game::safe_mem::Read32(ctx.esp);
        if (pc == 0x00126FF2u || pc == 0x0012E61Au) {
            ctx.esp += 8u;  // ret 0x04
            return;
        }
    }
    __imp__sub_003423D0(ctx, base);
}

X86_FUNC(sub_00344350) {
    auto& step = game::mods::vehicle::air_step;
    const bool air = step.ics && ctx.ecx == step.ics;
    if (!air && !game::mods::player::HasDriveRotation(ctx.ecx)) {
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
    const float scale = air && game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed) ? step.scale : 1.0f;
    float delta[3];
    for (int i = 0; i < 3; ++i) {
        delta[i] = original[i] * scale;
        if (!std::isfinite(delta[i])) {
            __imp__sub_00344350(ctx, base);
            return;
        }
    }
    const float seconds = game::mods::vehicle::RotationStepSeconds(game::safe_mem::Read32(ctx.esp), ctx,
                                                                   game::safe_mem::ReadF32(0x004B2D48u));
    const bool changed = game::mods::player::AdjustDriveRotation(ctx.ecx, seconds, delta) || scale != 1.0f ||
                         (air && game::mods::vehicle::AdjustIntegratedTurn(ctx, delta));
    if (changed) std::memcpy(base + axis, delta, sizeof(delta));
    __imp__sub_00344350(ctx, base);
    if (changed) std::memcpy(base + axis, original, sizeof(original));
    if (air) for (int i = 0; i < 3; ++i) step.delta[i] += delta[i];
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
    if (!is_bike || !game::mods::player::DrivingBike(true)) return false;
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

void RefillRegisteredNos(uint32_t nitro) {
    const int bottles = game::mods::cars::InstalledNos(nitro);
    if (!bottles) return;
    EnsureNitroCapacity(nitro, bottles, false);
    if (static_cast<int16_t>(kernel::R16(nitro + 0x12u)) < bottles) kernel::W16(nitro + 0x12u, bottles);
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
    RefillRegisteredNos(nitro);
}

X86_FUNC(sub_00128C20) {
    const uint32_t nitro = ctx.ecx;
    __imp__sub_00128C20(ctx, base);
    const int32_t bonus = game::mods::vehicle::BikeNosBonus();
    uint32_t player_nitro = 0u;
    if (bonus > 0 && IsLocalPlayerBikeAndGetNitro(player_nitro) && player_nitro == nitro) {
        ApplyBikeNitroBonusToStruct(nitro, bonus, false, true);
    }
    RefillRegisteredNos(nitro);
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

static bool ReadBasis(uint32_t ics, AirBasis& sample) {
    std::memcpy(sample.right, kernel::HostPtr(ics + 0x5Cu), sizeof(sample.right));
    std::memcpy(sample.up, kernel::HostPtr(ics + 0x68u), sizeof(sample.up));
    std::memcpy(sample.back, kernel::HostPtr(ics + 0x74u), sizeof(sample.back));
    for (const float* v : {sample.right, sample.up, sample.back}) {
        const float norm = Dot(v, v);
        if (!(norm > 0.8f && norm < 1.2f)) return false;
    }
    return true;
}

// Keep one pre-control sample per tick, even if several Lua listeners read it.
static bool SamplePose(uint32_t ics, AirState& state) {
    if (pose.ics != ics) {
        Pose sample{};
        sample.ics = ics;
        if (!ReadBasis(ics, sample)) return false;
        pose = sample;
    }
    if (previous_pose.ics != ics) return true;
    const auto* a = previous_pose.right;
    const auto* b = pose.right;
    if (std::abs(a[1]) < 0.95f && std::abs(b[1]) < 0.95f) {
        state.spin_delta = std::atan2(a[2] * b[0] - a[0] * b[2], a[0] * b[0] + a[2] * b[2]);
    }
    const auto angles = previous_pose.trick != AirTrickMode::None && previous_air_step.ics == ics
                            ? previous_pose.Project(previous_air_step.delta)
                            : previous_pose.DeltaTo(pose);
    state.roll_delta = angles.roll;
    state.flip_delta = angles.flip;
    return true;
}

bool ReadAirborne(uint32_t sim, bool& airborne) {
    const uint32_t count = safe_mem::Read32(sim + 0x18u);
    const uint32_t wheels = safe_mem::Read32(sim + 0x1Cu);
    if (count < 2u || count > 8u || !safe_mem::CanAccess(wheels, count * 4u)) return false;
    airborne = true;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t wheel = safe_mem::Read32(wheels + i * 4u);
        // Match vehCarSim's grounded-wheel count in sub_000A3490: the suspension
        // solver writes +0x165 only after accepting a wheel contact.
        if (!safe_mem::CanAccess(wheel, 0x166u)) return false;
        const uint8_t hit = safe_mem::Read8(wheel + 0x165u, 0xFFu);
        if (hit > 1u) return false;
        if (hit) airborne = false;
    }
    return true;
}

bool GetPlayerAirState(AirState& state) {
    const uint32_t sim = LocalDrivingSim();
    if (!sim) return false;
    bool airborne;
    if (!ReadAirborne(sim, airborne)) return false;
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
    state.hydraulics_installed = input.has_hydraulics.load(std::memory_order_relaxed);
    state.hydraulics_active = input.hydraulics_active.load(std::memory_order_relaxed);
    state.has_nos = input.has_nos.load(std::memory_order_relaxed);
    state.is_bike = input.is_bike.load(std::memory_order_relaxed);
    state.speed_kmh = input.speed_kmh.load(std::memory_order_relaxed);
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

static bool Turn(X86Context& caller, uint8_t* base, uint32_t sim, uint32_t expected_ics, const float delta[3]) {
    if (!base) return false;
    const uint32_t collider = safe_mem::Read32(sim + 0x68u);
    const uint32_t ics = safe_mem::Read32(collider + 0x10u);
    const uint32_t mat = safe_mem::Read32(collider + 0x14u);
    const uint32_t bound = safe_mem::Read32(collider + 0x0Cu);
    const uint32_t vtable = safe_mem::Read32(ics);
    if (!ics || ics != expected_ics || !safe_mem::CanAccess(mat, 48u) || (bound && !safe_mem::CanAccess(bound, 0x38u)) ||
        !safe_mem::CanAccess(vtable, 0x4Cu) || !safe_mem::Read32(vtable + 0x48u)) return false;

    X86Context ctx = caller;
    if (ctx.esp < 4224u) return false;
    const uint32_t vector = (ctx.esp - 128u) & ~0xFu;
    if (!safe_mem::CanAccess(vector - 4096u, 4108u)) return false;
    std::memcpy(base + vector, delta, 3 * sizeof(float));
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

// The race manager walks mcRacers at 0x1E4893/0x1E48A2. Their vehCar is
// at +0x20 (0x1EE1A8); the traffic manager owns a separate array.
static bool StepRacer(X86Context& caller, uint8_t* base, uint32_t slot, uint32_t racer,
                      uint32_t player_sim, uint32_t player_ics, float dt) {
    const uint32_t car = safe_mem::Read32(racer + 0x20u);
    const uint32_t driver = safe_mem::Read32(racer + 0x5Cu);
    // Both regular driver constructors set racer kind 1 (0x1ED591/0x1ED5D5).
    // Their base constructor links the driver back to its racer at 0x1EBF57.
    if (safe_mem::Read32(racer + 0x68u) != 1u || !safe_mem::CanAccess(driver, 0x10u) ||
        safe_mem::Read32(driver + 0x0Cu) != racer || !safe_mem::CanAccess(car, 12u) ||
        car == safe_mem::Read32(player_sim + 4u)) return false;
    const uint32_t kind = safe_mem::Read32(driver + 8u);
    if (kind != 2u && kind != 3u) return false;  // mcRacer update at 0x1EE3BA
    const uint32_t sim = safe_mem::Read32(car + 8u);
    if (sim == player_sim || !safe_mem::CanAccess(sim, 0x184u) || safe_mem::Read32(sim + 4u) != car ||
        safe_mem::Read32(sim + 0x18u) != 4u) return false;
    const uint32_t collider = safe_mem::Read32(sim + 0x68u);
    if (!safe_mem::CanAccess(collider, 0x18u)) return false;
    const uint32_t ics = safe_mem::Read32(collider + 0x10u);
    if (ics == player_ics || !safe_mem::CanAccess(ics, 0x1A4u)) return false;
    for (uint32_t i = 0; i < slot; ++i) {
        if (ai.racers[i].ics == ics) return false;
    }
    bool airborne;
    if (!ReadAirborne(sim, airborne)) return false;
    auto& entry = ai.racers[slot];
    if (entry.sim != sim || entry.ics != ics) entry = {sim, ics};
    const float angle = entry.trick.Step(airborne, dt, safe_mem::ReadF32(ics + 0x6Cu),
                                        safe_mem::ReadF32(ics + 0x48u), slot);
    if (angle == 0.0f) return true;
    AirBasis basis;
    if (!ReadBasis(ics, basis)) return false;

    // Match mcRacer's simulation check at 0x1EE1F1 before changing the pose.
    const uint32_t vtable = safe_mem::Read32(sim);
    if (!safe_mem::CanAccess(vtable, 0x30u) || caller.esp < 4224u) return false;
    const uint32_t active = safe_mem::Read32(vtable + 0x2Cu);
    X86Context ctx = caller;
    ctx.esp = (ctx.esp - 128u) & ~0xFu;
    if (!active || !safe_mem::CanAccess(ctx.esp - 4096u, 4096u)) return false;
    ctx.ecx = sim;
    X86_PUSH32(0u);
    x86_icall(ctx, base, active);
    if (!(ctx.eax & 0xFFu)) return false;

    const auto* axis = entry.trick.flip ? basis.right : basis.back;
    const float delta[] = {angle * axis[0], angle * axis[1], angle * axis[2]};
    return Turn(caller, base, sim, ics, delta);
}

void ControlAiTricks(X86Context& caller, uint8_t* base) {
    if (ai.updated) return;
    const uint32_t player = LocalDrivingSim();
    const uint32_t timer = safe_mem::Read32(0x00557EECu);
    if (!base || !player || !safe_mem::CanAccess(timer, 8u) || safe_mem::Read32(timer + 4u) != 5u) {
        ai = {};
        return;
    }
    const uint32_t collider = safe_mem::Read32(player + 0x68u);
    const uint32_t player_ics = collider ? safe_mem::Read32(collider + 0x10u) : 0u;
    const uint32_t city = safe_mem::Read32(0x00533E24u);
    const uint32_t event = safe_mem::CanAccess(city, 8u) ? safe_mem::Read32(city + 4u) : 0u;
    const uint32_t manager = safe_mem::Read32(0x00534074u);
    // The manager copies the current event's opponent count at 0x1E43E2.
    // Cruise (mode 1) also has a roster and can have a running timer.
    if (!safe_mem::CanAccess(manager, 12u) || !safe_mem::CanAccess(event, 0x1Cu) ||
        safe_mem::Read32(event + 0x10u) == 1u) {
        ai = {};
        return;
    }
    const uint32_t count = safe_mem::Read32(manager);
    const uint32_t entries = safe_mem::Read32(manager + 8u);
    constexpr uint32_t stride = 0x43Cu;
    if (!safe_mem::CanAccess(player_ics, 0x1A4u) || !count || count > ai.racers.size() ||
        count != safe_mem::Read32(event + 0x18u) || !safe_mem::CanAccess(entries, count * stride)) {
        ai = {};
        return;
    }
    if (ai.timer != timer || ai.event != event || ai.entries != entries || ai.count != count) {
        ai = {timer, event, entries, count};
    }
    ai.updated = true;
    const float dt = safe_mem::ReadF32(0x004B2D48u);
    for (uint32_t i = 0; i < count; ++i) {
        if (!StepRacer(caller, base, i, entries + i * stride, player, player_ics, dt)) ai.racers[i] = {};
    }
}

bool SpinAirborne(X86Context& caller, uint8_t* base, float degrees_per_second) {
    AirState state;
    if (!std::isfinite(degrees_per_second) || !GetPlayerAirState(state) || !state.airborne) return false;
    const float radians = std::clamp(degrees_per_second, -1440.0f, 1440.0f) * state.dt * kRadians;
    const float delta[] = {0.0f, radians, 0.0f};
    return radians != 0.0f && Turn(caller, base, state.vehicle_id, pose.ics, delta);
}

static bool StartAirCommand(X86Context& caller, uint8_t* base, const AirState& state,
                            float scale, float minimum_dps, AirControl control, AirTrickMode trick) {
    Pose next = pose;
    next.control = control;
    next.trick = trick;
    float omega[3], delta[3]{};
    std::memcpy(omega, base + pose.ics + 0x50u, sizeof(omega));
    auto add = [&](AxisCommand& command, const float axis[3], float input) {
        const float native = Dot(axis, omega);
        command.rate = AirRate::FromInput(input, scale, minimum_dps, state.dt);
        command.added_rate = command.rate.Target(native) - native;
        for (int i = 0; i < 3; ++i) delta[i] += axis[i] * command.added_rate * state.dt;
    };
    if (const auto* axis = next.SteeringAxis()) add(next.steer, axis, state.steer);
    if (next.Flipping()) add(next.lean, next.right, state.lean);
    const float length_sq = Dot(delta, delta);
    if (!std::isfinite(length_sq)) return false;

    // Track the immediate turn once, then reconcile it with each native step.
    const auto saved = air_step;
    if (air_step.ics != pose.ics) air_step = {pose.ics};
    air_step.scale = 1.0f;
    if (length_sq > 1e-12f && !Turn(caller, base, state.vehicle_id, pose.ics, delta)) {
        air_step = saved;
        return false;
    }
    pose = next;
    return true;
}

static bool CanControlAir(uint8_t* base, float scale, float minimum_dps, AirState& state) {
    return base && std::isfinite(scale) && std::isfinite(minimum_dps) &&
           game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed) &&
           GetPlayerAirState(state) && state.airborne && std::isfinite(state.steer) && std::isfinite(state.lean);
}

AirControl ControlAirRotation(X86Context& caller, uint8_t* base, float scale, float minimum_dps) {
    AirState state;
    if (!CanControlAir(base, scale, minimum_dps, state)) return AirControl::None;
    if (pose.Commanded()) return pose.control;

    // Car 0x126FED/0x127008 and bike 0x12E615/0x12E62E use yaw and pitch.
    // Keep the previous axis near a diagonal to avoid oscillating between tricks.
    const float x = std::abs(state.steer), y = std::abs(state.lean);
    if (std::max(x, y) < 0.15f) return AirControl::None;
    bool spin = x >= y;
    if (previous_pose.ics == pose.ics && previous_pose.control != AirControl::None &&
        std::min(x, y) >= 0.15f && std::abs(x - y) < 0.08f) {
        spin = previous_pose.control == AirControl::Spin;
    }
    const auto mode = spin ? AirControl::Spin : AirControl::Flip;
    return StartAirCommand(caller, base, state, scale, minimum_dps, mode, AirTrickMode::None)
               ? mode : AirControl::None;
}

AirTrickMode ControlAirTricks(X86Context& caller, uint8_t* base, float scale, float minimum_dps) {
    AirState state;
    if (!CanControlAir(base, scale, minimum_dps, state)) return AirTrickMode::None;
    if (pose.Commanded()) return pose.trick;
    const bool roll = std::abs(state.steer) >= 0.15f;
    const bool flip = std::abs(state.lean) >= 0.15f;
    if (!roll && !flip) return AirTrickMode::None;

    const auto mode = roll && flip ? AirTrickMode::RollFlip : roll ? AirTrickMode::Roll : AirTrickMode::Flip;
    return StartAirCommand(caller, base, state, scale, minimum_dps, AirControl::None, mode)
               ? mode : AirTrickMode::None;
}

bool SetAirRotationScale(float scale) {
    AirState state;
    if (!std::isfinite(scale) || !GetPlayerAirState(state) || !state.airborne) return false;
    if (air_step.ics != pose.ics) air_step = {pose.ics};
    if (!pose.Commanded()) air_step.scale = std::clamp(scale, 1.0f, 3.0f);
    return true;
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
