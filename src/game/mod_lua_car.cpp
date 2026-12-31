#include "game/mod_lua_bindings.h"
#include "game/mod_scale.h"
#include "game/mod_player.h"

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#ifndef MC3DR_MOD_HOST_TEST
#include "game/mod_vehicle.h"
#include "game/guest_mem_safe.h"
#include "game/touch_context.h"
#include "host.h"
#endif

namespace game::mods::lua {
namespace {

#ifndef MC3DR_MOD_HOST_TEST
uint32_t GetPlayerCarVa() {
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    return car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
}
#endif

int LuaCarSetScale(lua_State* L) {
    const Scale3 scale{static_cast<float>(luaL_checknumber(L, 1)),
                       static_cast<float>(luaL_checknumber(L, 2)),
                       static_cast<float>(luaL_checknumber(L, 3))};
    lua_pushboolean(L, vehicle::SetScale(scale));
    return 1;
}

int LuaCarGetScale(lua_State* L) {
    const auto scale = vehicle::GetScale();
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, scale.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, scale.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, scale.z); lua_setfield(L, -2, "z");
    return 1;
}

int LuaCarResetScale(lua_State*) {
    vehicle::SetScale({});
    return 0;
}

int LuaCarGetPlayerPos(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    const uint32_t veh = player ? game::safe_mem::Read32(player + 0x14u, 0u) : 0u;
    const uint32_t mat = veh ? game::safe_mem::Read32(veh + 0x1Cu, 0u) : 0u;
    if (mat && game::safe_mem::CanAccess(mat + 0x34u, 12u)) {
        const float x = game::safe_mem::ReadF32(mat + 0x34u, 0.0f);
        const float y = game::safe_mem::ReadF32(mat + 0x38u, 0.0f);
        const float z = game::safe_mem::ReadF32(mat + 0x3Cu, 0.0f);
        if (std::isfinite(x) && std::isfinite(y) && std::isfinite(z)) {
            lua_createtable(L, 0, 3);
            lua_pushnumber(L, x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, z); lua_setfield(L, -2, "z");
            return 1;
        }
    }
#else
    (void)L;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaCarGetSpecialFill(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    if (player && game::safe_mem::CanAccess(player + 0xD4u, 4u)) {
        const float fill = game::safe_mem::ReadF32(player + 0xD4u, 0.0f);
        if (std::isfinite(fill)) {
            lua_pushnumber(L, fill);
            return 1;
        }
    }
#else
    (void)L;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaCarSetSpecialFill(lua_State* L) {
    const float fill = std::clamp(static_cast<float>(luaL_checknumber(L, 1)), 0.0f, 1.0f);
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    if (player && game::safe_mem::CanAccess(player + 0xD4u, 4u)) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &fill, sizeof(bits));
        kernel::W32(player + 0xD4u, bits);
        lua_pushboolean(L, 1);
        return 1;
    }
#else
    (void)fill;
#endif
    lua_pushboolean(L, 0);
    return 1;
}

int LuaCarWeightTransferHeld(lua_State* L) {
    bool held = false;
#ifndef MC3DR_MOD_HOST_TEST
    held = tl_guest_ctx && !host::IsAdvancedOptionsOpen() &&
           game::Telemetry().weight_transfer_held.load(std::memory_order_relaxed);
#endif
    lua_pushboolean(L, held);
    return 1;
}

int LuaCarGetAirState(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    vehicle::AirState state;
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen() && vehicle::GetPlayerAirState(state)) {
        lua_createtable(L, 0, 19);
        lua_pushinteger(L, state.vehicle_id); lua_setfield(L, -2, "vehicle_id");
        lua_pushboolean(L, state.airborne);   lua_setfield(L, -2, "airborne");
        lua_pushnumber(L, state.dt);          lua_setfield(L, -2, "dt");
        lua_pushnumber(L, state.up_y);        lua_setfield(L, -2, "up_y");
        lua_pushnumber(L, state.rotation[0]); lua_setfield(L, -2, "rotation_x");
        lua_pushnumber(L, state.rotation[1]); lua_setfield(L, -2, "rotation_y");
        lua_pushnumber(L, state.rotation[2]); lua_setfield(L, -2, "rotation_z");
        lua_pushnumber(L, state.steer);       lua_setfield(L, -2, "steer");
        lua_pushnumber(L, state.lean);        lua_setfield(L, -2, "lean");
        lua_pushnumber(L, state.spin_delta);  lua_setfield(L, -2, "spin_delta");
        lua_pushnumber(L, state.flip_delta);  lua_setfield(L, -2, "flip_delta");
        lua_pushnumber(L, state.roll_delta);  lua_setfield(L, -2, "roll_delta");
        lua_pushnumber(L, state.air_time);    lua_setfield(L, -2, "air_time");
        lua_pushboolean(L, state.nitro_active); lua_setfield(L, -2, "nitro_active");
        lua_pushboolean(L, state.hydraulics_installed); lua_setfield(L, -2, "hydraulics_installed");
        lua_pushboolean(L, state.hydraulics_active); lua_setfield(L, -2, "hydraulics_active");
        lua_pushboolean(L, state.has_nos); lua_setfield(L, -2, "has_nos");
        lua_pushboolean(L, state.is_bike); lua_setfield(L, -2, "is_bike");
        lua_pushnumber(L, state.speed_kmh); lua_setfield(L, -2, "speed_kmh");
        return 1;
    }
#endif
    lua_pushnil(L);
    return 1;
}

int LuaCarSpinAirborne(lua_State* L) {
    const float rate = static_cast<float>(luaL_checknumber(L, 1));
    bool applied = false;
#ifndef MC3DR_MOD_HOST_TEST
    applied = tl_guest_ctx && !host::IsAdvancedOptionsOpen() &&
              vehicle::SpinAirborne(*tl_guest_ctx, tl_guest_base, rate);
#else
    (void)rate;
#endif
    lua_pushboolean(L, applied);
    return 1;
}

int LuaCarScaleAirRotation(lua_State* L) {
    const float scale = static_cast<float>(luaL_checknumber(L, 1));
    bool ok = false;
#ifndef MC3DR_MOD_HOST_TEST
    ok = tl_guest_ctx && !host::IsAdvancedOptionsOpen() && vehicle::SetAirRotationScale(scale);
#else
    (void)scale;
#endif
    lua_pushboolean(L, ok);
    return 1;
}

int LuaCarTryRewardBoost(lua_State* L) {
    bool ok = false;
#ifndef MC3DR_MOD_HOST_TEST
    ok = tl_guest_ctx && !host::IsAdvancedOptionsOpen() &&
         vehicle::TryRewardBoost(*tl_guest_ctx, tl_guest_base);
#endif
    lua_pushboolean(L, ok);
    return 1;
}

int LuaCarAddNos(lua_State* L) {
    const auto count = std::clamp<lua_Integer>(luaL_checkinteger(L, 1), 0, 10);
    int added = 0;
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen()) added = vehicle::AddPlayerNos(static_cast<int>(count));
#else
    (void)count;
#endif
    lua_pushinteger(L, added);
    return 1;
}

int LuaCarRefillNos(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    const uint32_t veh_p14 = player ? game::safe_mem::Read32(player + 0x14u, 0u) : 0u;
    const uint32_t veh_phys = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t nitro = veh_phys ? game::safe_mem::Read32(veh_phys + 0x180u, 0u) : 0u;
    if (nitro && game::safe_mem::CanAccess(nitro + 0x10u, 4u)) {
        const int16_t cap = static_cast<int16_t>(kernel::R16(nitro + 0x10u));
        const int16_t max_nos = static_cast<int16_t>(kernel::R16(nitro + 0x0Eu));
        const int16_t target = std::max(cap, max_nos);
        if (target > 0) {
            kernel::W16(nitro + 0x12u, static_cast<uint16_t>(target));
            lua_pushboolean(L, 1);
            return 1;
        }
    }
#else
    (void)L;
#endif
    lua_pushboolean(L, 0);
    return 1;
}

int LuaCarIsBike(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    const uint32_t veh_p14 = player ? game::safe_mem::Read32(player + 0x14u, 0u) : 0u;
    const uint32_t veh_p4c = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x4Cu, 0u) : 0u;
    const uint32_t veh_p08 = veh_p4c ? game::safe_mem::Read32(veh_p4c + 0x08u, 0u) : 0u;
    const bool is_bike = (veh_p08 != 0u) && (game::safe_mem::Read32(veh_p08 + 0x3808u, 0u) == 2u);
    lua_pushboolean(L, game::mods::player::DrivingBike(is_bike));
#else
    lua_pushboolean(L, player::DrivingBike(false));
#endif
    return 1;
}

int LuaCarGetLightState(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    const uint32_t car = player ? game::safe_mem::Read32(player + 0x14u, 0u) : 0u;
    const uint32_t model = car ? game::safe_mem::Read32(car + 0x0Cu, 0u) : 0u;
    const uint32_t simulation = car ? game::safe_mem::Read32(car + 0x08u, 0u) : 0u;
    if (model && simulation && game::safe_mem::CanAccess(model + 0x132u, 1u) &&
        game::safe_mem::CanAccess(simulation + 0x74u, 4u)) {
        const bool headlights = game::safe_mem::Read8(model + 0x132u, 0u) != 0u;
        const float brake = std::clamp(game::safe_mem::ReadF32(simulation + 0x74u, 0.0f), 0.0f, 1.0f);
        lua_createtable(L, 0, 3);
        lua_pushboolean(L, headlights); lua_setfield(L, -2, "headlights");
        lua_pushboolean(L, headlights); lua_setfield(L, -2, "tail_lights");
        lua_pushboolean(L, brake > 0.08f); lua_setfield(L, -2, "brake_lights");
        return 1;
    }
#else
    (void)L;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaCarGetNos(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t player = GetPlayerCarVa();
    const uint32_t veh_p14 = player ? game::safe_mem::Read32(player + 0x14u, 0u) : 0u;
    const uint32_t veh_phys = veh_p14 ? game::safe_mem::Read32(veh_p14 + 0x08u, 0u) : 0u;
    const uint32_t nitro = veh_phys ? game::safe_mem::Read32(veh_phys + 0x180u, 0u) : 0u;
    if (nitro && game::safe_mem::CanAccess(nitro + 0x0Eu, 6u)) {
        const int16_t max_nos = static_cast<int16_t>(kernel::R16(nitro + 0x0Eu));
        const int16_t cur_nos = static_cast<int16_t>(kernel::R16(nitro + 0x12u));
        lua_pushinteger(L, cur_nos);
        lua_pushinteger(L, max_nos);
        return 2;
    }
#else
    (void)L;
#endif
    lua_pushnil(L);
    lua_pushnil(L);
    return 2;
}

int LuaCarSetBikeNosBonus(lua_State* L) {
    const int32_t bonus = static_cast<int32_t>(luaL_checkinteger(L, 1));
#ifndef MC3DR_MOD_HOST_TEST
    vehicle::SetBikeNosBonus(bonus);
    vehicle::ApplyBikeNosBonusToCurrentPlayer();
#else
    (void)bonus;
#endif
    return 0;
}

int LuaCarControlAirRotation(lua_State* L) {
    const float scale = static_cast<float>(luaL_checknumber(L, 1));
    const float floor = static_cast<float>(luaL_optnumber(L, 2, 360.0));
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen()) {
        const auto control = vehicle::ControlAirRotation(*tl_guest_ctx, tl_guest_base, scale, floor);
        if (control != vehicle::AirControl::None) {
            lua_pushstring(L, control == vehicle::AirControl::Spin ? "spin" : "flip");
            return 1;
        }
    }
#else
    (void)scale; (void)floor;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaCarControlAiTricks(lua_State*) {
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen()) {
        vehicle::ControlAiTricks(*tl_guest_ctx, tl_guest_base);
    }
#endif
    return 0;
}

int LuaCarControlAirTricks(lua_State* L) {
    const float scale = static_cast<float>(luaL_checknumber(L, 1));
    const float minimum = static_cast<float>(luaL_optnumber(L, 2, 360.0));
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen()) {
        const auto mode = vehicle::ControlAirTricks(*tl_guest_ctx, tl_guest_base, scale, minimum);
        if (mode == vehicle::AirTrickMode::Roll) lua_pushliteral(L, "roll");
        else if (mode == vehicle::AirTrickMode::Flip) lua_pushliteral(L, "flip");
        else if (mode == vehicle::AirTrickMode::RollFlip) lua_pushliteral(L, "roll+flip");
        else lua_pushnil(L);
        return 1;
    }
#else
    (void)scale; (void)minimum;
#endif
    lua_pushnil(L);
    return 1;
}

}  // namespace

void RegisterCarFunctions(lua_State* L) {
    lua_pushcfunction(L, LuaCarSetScale);           lua_setfield(L, -2, "set_scale");
    lua_pushcfunction(L, LuaCarGetScale);           lua_setfield(L, -2, "get_scale");
    lua_pushcfunction(L, LuaCarResetScale);         lua_setfield(L, -2, "reset_scale");
    lua_pushcfunction(L, LuaCarControlAiTricks);    lua_setfield(L, -2, "control_ai_tricks");
    lua_pushcfunction(L, LuaCarControlAirRotation); lua_setfield(L, -2, "control_air_rotation");
    lua_pushcfunction(L, LuaCarControlAirTricks);   lua_setfield(L, -2, "control_air_tricks");
    lua_pushcfunction(L, LuaCarWeightTransferHeld); lua_setfield(L, -2, "weight_transfer_held");
    lua_pushcfunction(L, LuaCarGetAirState);        lua_setfield(L, -2, "get_air_state");
    lua_pushcfunction(L, LuaCarSpinAirborne);       lua_setfield(L, -2, "spin_airborne");
    lua_pushcfunction(L, LuaCarScaleAirRotation);   lua_setfield(L, -2, "scale_air_rotation");
    lua_pushcfunction(L, LuaCarTryRewardBoost);     lua_setfield(L, -2, "try_reward_boost");
    lua_pushcfunction(L, LuaCarAddNos);             lua_setfield(L, -2, "add_nos");
    lua_pushcfunction(L, LuaCarGetPlayerPos);    lua_setfield(L, -2, "get_player_pos");
    lua_pushcfunction(L, LuaCarGetSpecialFill);  lua_setfield(L, -2, "get_special_fill");
    lua_pushcfunction(L, LuaCarSetSpecialFill);  lua_setfield(L, -2, "set_special_fill");
    lua_pushcfunction(L, LuaCarRefillNos);       lua_setfield(L, -2, "refill_nos");
    lua_pushcfunction(L, LuaCarIsBike);          lua_setfield(L, -2, "is_bike");
    lua_pushcfunction(L, LuaCarGetLightState);  lua_setfield(L, -2, "get_light_state");
    lua_pushcfunction(L, LuaCarGetNos);          lua_setfield(L, -2, "get_nos");
    lua_pushcfunction(L, LuaCarSetBikeNosBonus); lua_setfield(L, -2, "set_bike_nos_bonus");
}

}  // namespace game::mods::lua
