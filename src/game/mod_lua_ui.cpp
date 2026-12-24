#include "game/mod_lua_bindings.h"

#include <algorithm>
#include <string>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "host.h"
#ifndef MC3DR_MOD_HOST_TEST
#include "game/mod_hud.h"
#endif

namespace game::mods::lua {
namespace {

int LuaUiDialog(lua_State* L) {
    const char* title = luaL_checkstring(L, 1);
    const char* msg = luaL_optstring(L, 2, "");
    host::ShowModMessageDialog(title ? title : "", msg ? msg : "");
    return 0;
}

int LuaUiToast(lua_State* L) {
    const char* msg = luaL_checkstring(L, 1);
    host::ShowModToast(msg ? msg : "");
    return 0;
}

int CheckPosition(lua_State* L, int arg) {
    static const char* const names[] = {"left", "center", "right", "Left", "Center", "Right", nullptr};
    return luaL_checkoption(L, arg, "center", names) % 3;
}

#ifndef MC3DR_MOD_HOST_TEST
constexpr hud::Position positions[] = {hud::Position::Left, hud::Position::Center, hud::Position::Right};
#endif

int LuaUiText(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    const int pos = CheckPosition(L, 2);
    const float duration = static_cast<float>(luaL_optnumber(L, 3, 2.0));
    const auto color = static_cast<uint32_t>(luaL_optinteger(L, 4, 0xFFFFFFFFu));
#ifndef MC3DR_MOD_HOST_TEST
    hud::ShowNativeBanner(text, "", duration, color, color, positions[pos]);
#else
    (void)text; (void)pos; (void)duration; (void)color;
#endif
    return 0;
}

int LuaUiBanner(lua_State* L) {
    const char* title = luaL_checkstring(L, 1);
    const char* subtitle = luaL_optstring(L, 2, "");
    const int pos = CheckPosition(L, 6);
    const float duration = std::clamp(static_cast<float>(luaL_optnumber(L, 3, 4.0)), 0.5f, 15.0f);
    const uint32_t title_col = static_cast<uint32_t>(luaL_optinteger(L, 4, 0xFFF6C84CL));
    const uint32_t sub_col = static_cast<uint32_t>(luaL_optinteger(L, 5, 0xFFFFFFFFL));
#ifndef MC3DR_MOD_HOST_TEST
    hud::ShowNativeBanner(title ? title : "", subtitle ? subtitle : "",
                          duration, title_col, sub_col, positions[pos]);
#else
    (void)pos; (void)title; (void)subtitle; (void)duration; (void)title_col; (void)sub_col;
#endif
    return 0;
}

int LuaUiCollectibleSplash(lua_State* L) {
    bool ok = false;
#ifndef MC3DR_MOD_HOST_TEST
    int32_t count = 0;
    int32_t total = 0;
    std::string custom_text;
    if (lua_type(L, 1) == LUA_TNUMBER && lua_type(L, 2) == LUA_TNUMBER) {
        count = static_cast<int32_t>(lua_tointeger(L, 1));
        total = static_cast<int32_t>(lua_tointeger(L, 2));
    } else {
        const char* txt = luaL_checkstring(L, 1);
        if (txt) custom_text = txt;
    }
    if (tl_guest_ctx && tl_guest_base) {
        ok = hud::TriggerCollectibleSplash(*tl_guest_ctx, tl_guest_base,
                                           count, total, custom_text);
    }
    if (!ok) {
        const std::string fallback =
            !custom_text.empty()
                ? custom_text
                : ("COLLECTED " + std::to_string(count) + " OF " + std::to_string(total));
        hud::ShowNativeBanner(fallback, "", 3.8f, 0xFFF6C84Cu, 0xFFFFFFFFu);
    }
#else
    (void)L;
#endif
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

}  // namespace

void RegisterUiFunctions(lua_State* L) {
    lua_pushcfunction(L, LuaUiText);              lua_setfield(L, -2, "text");
    lua_pushcfunction(L, LuaUiDialog);            lua_setfield(L, -2, "dialog");
    lua_pushcfunction(L, LuaUiToast);             lua_setfield(L, -2, "toast");
    lua_pushcfunction(L, LuaUiBanner);            lua_setfield(L, -2, "banner");
    lua_pushcfunction(L, LuaUiCollectibleSplash); lua_setfield(L, -2, "collectible_splash");
}

}  // namespace game::mods::lua
