#include "game/mod_lua_bindings.h"
#include "game/mod_radio.h"

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

namespace game::mods::lua {
namespace {

namespace fs = std::filesystem;

bool HasParentTraversal(const fs::path& p) {
    for (const auto& part : p) {
        if (part == "..") return true;
    }
    return false;
}

bool ResolveRadioPath(lua_State* L, int arg_idx, std::string& out_path, std::string& out_error) {
    size_t len = 0;
    const char* raw_c = luaL_checklstring(L, arg_idx, &len);
    if (!raw_c || len == 0u || len > 512u || std::memchr(raw_c, '\0', len) != nullptr) {
        out_error = "invalid path";
        return false;
    }
    const std::string raw(raw_c, len);
    const fs::path p(raw);
    if (HasParentTraversal(p)) {
        out_error = "path must not contain '..'";
        return false;
    }
    if (p.is_absolute()) {
        out_path = p.lexically_normal().string();
        return true;
    }
    const char* mod_dir = lua_tostring(L, lua_upvalueindex(1));
    if (!mod_dir || mod_dir[0] == '\0') {
        out_error = "relative path requires a mod directory";
        return false;
    }
    out_path = (fs::path(mod_dir) / p).lexically_normal().string();
    return true;
}

void ReadBoolOpt(lua_State* L, int table_idx, const char* key, bool& out_val) {
    lua_getfield(L, table_idx, key);
    if (!lua_isnil(L, -1)) {
        out_val = (lua_toboolean(L, -1) != 0);
    }
    lua_pop(L, 1);
}

int LuaRadioSetFolder(lua_State* L) {
    std::string resolved;
    std::string err;
    if (!ResolveRadioPath(L, 1, resolved, err)) {
        lua_pushnil(L);
        lua_pushstring(L, err.c_str());
        return 2;
    }

    radio::FolderConfig cfg;
    if (lua_istable(L, 2)) {
        lua_getfield(L, 2, "station");
        if (lua_isstring(L, -1)) {
            cfg.station_name = lua_tostring(L, -1);
        }
        lua_pop(L, 1);

        lua_getfield(L, 2, "station_name");
        if (lua_isstring(L, -1)) {
            cfg.station_name = lua_tostring(L, -1);
        }
        lua_pop(L, 1);

        lua_getfield(L, 2, "volume");
        if (lua_isnumber(L, -1)) {
            cfg.volume = static_cast<float>(lua_tonumber(L, -1));
        }
        lua_pop(L, 1);

        ReadBoolOpt(L, 2, "shuffle", cfg.shuffle);
        ReadBoolOpt(L, 2, "mute_native", cfg.mute_native);
        ReadBoolOpt(L, 2, "hud_banner", cfg.hud_banner);
        ReadBoolOpt(L, 2, "intercept_controls", cfg.intercept_controls);
        ReadBoolOpt(L, 2, "autoplay", cfg.autoplay);
        ReadBoolOpt(L, 2, "recursive", cfg.recursive);
    }

    uint32_t count = 0;
    if (!radio::SetFolder(resolved, cfg, count, err)) {
        lua_pushnil(L);
        lua_pushstring(L, err.c_str());
        return 2;
    }
    lua_pushinteger(L, static_cast<lua_Integer>(count));
    return 1;
}

int LuaRadioClearTracks(lua_State*) {
    radio::ClearTracks();
    return 0;
}

int LuaRadioAddTrack(lua_State* L) {
    std::string resolved;
    std::string err;
    if (!ResolveRadioPath(L, 1, resolved, err)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, err.c_str());
        return 2;
    }
    const char* title_c = luaL_optstring(L, 2, "");
    const std::string title = title_c ? title_c : "";
    if (!radio::AddTrack(resolved, title, err)) {
        lua_pushboolean(L, 0);
        lua_pushstring(L, err.c_str());
        return 2;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int LuaRadioPlay(lua_State* L) {
    uint32_t idx = 0;
    if (lua_isnumber(L, 1)) {
        const lua_Integer v = luaL_checkinteger(L, 1);
        idx = v > 0 ? static_cast<uint32_t>(v) : 0u;
    }
    lua_pushboolean(L, radio::Play(idx) ? 1 : 0);
    return 1;
}

int LuaRadioPause(lua_State*) {
    radio::Pause();
    return 0;
}

int LuaRadioResume(lua_State*) {
    radio::Resume();
    return 0;
}

int LuaRadioStop(lua_State*) {
    radio::Stop();
    return 0;
}

int LuaRadioNext(lua_State* L) {
    lua_pushboolean(L, radio::NextTrack() ? 1 : 0);
    return 1;
}

int LuaRadioPrev(lua_State* L) {
    lua_pushboolean(L, radio::PrevTrack() ? 1 : 0);
    return 1;
}

int LuaRadioSetStationName(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    radio::SetStationName(name ? name : "");
    return 0;
}

int LuaRadioSetShuffle(lua_State* L) {
    radio::SetShuffle(lua_toboolean(L, 1) != 0);
    return 0;
}

int LuaRadioSetVolume(lua_State* L) {
    radio::SetVolume(static_cast<float>(luaL_checknumber(L, 1)));
    return 0;
}

int LuaRadioSetMuteNative(lua_State* L) {
    radio::SetMuteNative(lua_toboolean(L, 1) != 0);
    return 0;
}

int LuaRadioSetHudBanner(lua_State* L) {
    radio::SetHudBanner(lua_toboolean(L, 1) != 0);
    return 0;
}

int LuaRadioSetInterceptControls(lua_State* L) {
    radio::SetInterceptControls(lua_toboolean(L, 1) != 0);
    return 0;
}

int LuaRadioState(lua_State* L) {
    const radio::RadioState st = radio::GetState();
    lua_createtable(L, 0, 16);
    lua_pushboolean(L, st.active ? 1 : 0);              lua_setfield(L, -2, "active");
    lua_pushboolean(L, st.playing ? 1 : 0);             lua_setfield(L, -2, "playing");
    lua_pushboolean(L, st.paused ? 1 : 0);              lua_setfield(L, -2, "paused");
    lua_pushstring(L, st.station_name.c_str());         lua_setfield(L, -2, "station_name");
    lua_pushstring(L, st.folder.c_str());               lua_setfield(L, -2, "folder");
    lua_pushstring(L, st.track_title.c_str());          lua_setfield(L, -2, "track_title");
    lua_pushstring(L, st.track_path.c_str());           lua_setfield(L, -2, "track_path");
    lua_pushinteger(L, static_cast<lua_Integer>(st.track_index)); lua_setfield(L, -2, "track_index");
    lua_pushinteger(L, static_cast<lua_Integer>(st.track_count)); lua_setfield(L, -2, "track_count");
    lua_pushboolean(L, st.shuffle ? 1 : 0);             lua_setfield(L, -2, "shuffle");
    lua_pushnumber(L, st.volume);                       lua_setfield(L, -2, "volume");
    lua_pushboolean(L, st.mute_native ? 1 : 0);         lua_setfield(L, -2, "mute_native");
    lua_pushboolean(L, st.hud_banner ? 1 : 0);          lua_setfield(L, -2, "hud_banner");
    lua_pushboolean(L, st.intercept_controls ? 1 : 0);  lua_setfield(L, -2, "intercept_controls");
    lua_pushnumber(L, st.elapsed_sec);                  lua_setfield(L, -2, "elapsed_sec");
    lua_pushnumber(L, st.duration_sec);                 lua_setfield(L, -2, "duration_sec");
    return 1;
}

int LuaRadioTracks(lua_State* L) {
    const std::vector<radio::TrackInfo> list = radio::GetTracks();
    lua_createtable(L, static_cast<int>(list.size()), 0);
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& t = list[i];
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, static_cast<lua_Integer>(t.index)); lua_setfield(L, -2, "index");
        lua_pushstring(L, t.title.c_str());                      lua_setfield(L, -2, "title");
        lua_pushstring(L, t.path.c_str());                       lua_setfield(L, -2, "path");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

}  // namespace

void RegisterRadioFunctions(lua_State* L, const char* mod_dir) {
    const char* dir = mod_dir ? mod_dir : "";
    lua_pushstring(L, dir);
    lua_pushcclosure(L, LuaRadioSetFolder, 1);
    lua_setfield(L, -2, "set_folder");

    lua_pushcfunction(L, LuaRadioClearTracks);
    lua_setfield(L, -2, "clear_tracks");

    lua_pushstring(L, dir);
    lua_pushcclosure(L, LuaRadioAddTrack, 1);
    lua_setfield(L, -2, "add_track");

    lua_pushcfunction(L, LuaRadioPlay);                   lua_setfield(L, -2, "play");
    lua_pushcfunction(L, LuaRadioPause);                  lua_setfield(L, -2, "pause");
    lua_pushcfunction(L, LuaRadioResume);                 lua_setfield(L, -2, "resume");
    lua_pushcfunction(L, LuaRadioStop);                   lua_setfield(L, -2, "stop");
    lua_pushcfunction(L, LuaRadioNext);                   lua_setfield(L, -2, "next");
    lua_pushcfunction(L, LuaRadioPrev);                   lua_setfield(L, -2, "prev");
    lua_pushcfunction(L, LuaRadioSetStationName);         lua_setfield(L, -2, "set_station_name");
    lua_pushcfunction(L, LuaRadioSetShuffle);             lua_setfield(L, -2, "set_shuffle");
    lua_pushcfunction(L, LuaRadioSetVolume);              lua_setfield(L, -2, "set_volume");
    lua_pushcfunction(L, LuaRadioSetMuteNative);          lua_setfield(L, -2, "set_mute_native");
    lua_pushcfunction(L, LuaRadioSetHudBanner);           lua_setfield(L, -2, "set_hud_banner");
    lua_pushcfunction(L, LuaRadioSetInterceptControls);   lua_setfield(L, -2, "set_intercept_controls");
    lua_pushcfunction(L, LuaRadioState);                  lua_setfield(L, -2, "state");
    lua_pushcfunction(L, LuaRadioTracks);                 lua_setfield(L, -2, "tracks");
}

}  // namespace game::mods::lua
