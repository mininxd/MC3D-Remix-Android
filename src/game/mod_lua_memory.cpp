#include "game/mod_lua_bindings.h"

#include <cmath>
#include <cstring>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#ifndef MC3DR_MOD_HOST_TEST
#include "game/guest_mem_safe.h"
#endif

namespace game::mods::lua {
namespace {

int LuaMemReadU8(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 1u)) {
        lua_pushinteger(L, game::safe_mem::Read8(va, 0u));
        return 1;
    }
#else
    (void)va;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaMemReadU32(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 4u)) {
        lua_pushinteger(L, static_cast<lua_Integer>(game::safe_mem::Read32(va, 0u)));
        return 1;
    }
#else
    (void)va;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaMemReadF32(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 4u)) {
        lua_pushnumber(L, game::safe_mem::ReadF32(va, 0.0f));
        return 1;
    }
#else
    (void)va;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaMemWriteU8(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const uint8_t val = static_cast<uint8_t>(luaL_checkinteger(L, 2));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 1u)) {
        std::memcpy(kernel::HostPtr(va), &val, 1u);
        lua_pushboolean(L, 1);
        return 1;
    }
#else
    (void)va; (void)val;
#endif
    lua_pushboolean(L, 0);
    return 1;
}

int LuaMemWriteU32(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const uint32_t val = static_cast<uint32_t>(luaL_checkinteger(L, 2));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 4u)) {
        kernel::W32(va, val);
        lua_pushboolean(L, 1);
        return 1;
    }
#else
    (void)va; (void)val;
#endif
    lua_pushboolean(L, 0);
    return 1;
}

int LuaMemWriteF32(lua_State* L) {
    const uint32_t va = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float val = static_cast<float>(luaL_checknumber(L, 2));
#ifndef MC3DR_MOD_HOST_TEST
    if (game::safe_mem::CanAccess(va, 4u) && std::isfinite(val)) {
        uint32_t bits = 0u;
        std::memcpy(&bits, &val, 4u);
        kernel::W32(va, bits);
        lua_pushboolean(L, 1);
        return 1;
    }
#else
    (void)va; (void)val;
#endif
    lua_pushboolean(L, 0);
    return 1;
}

}  // namespace

void RegisterMemoryFunctions(lua_State* L) {
    lua_pushcfunction(L, LuaMemReadU8);   lua_setfield(L, -2, "read_u8");
    lua_pushcfunction(L, LuaMemReadU32);  lua_setfield(L, -2, "read_u32");
    lua_pushcfunction(L, LuaMemReadF32);  lua_setfield(L, -2, "read_f32");
    lua_pushcfunction(L, LuaMemWriteU8);  lua_setfield(L, -2, "write_u8");
    lua_pushcfunction(L, LuaMemWriteU32); lua_setfield(L, -2, "write_u32");
    lua_pushcfunction(L, LuaMemWriteF32); lua_setfield(L, -2, "write_f32");
}

}  // namespace game::mods::lua
