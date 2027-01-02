#include "game/mod_lua.h"
#include "game/mod_lua_bindings.h"
#include "game/mod_cars.h"
#include "game/mod_controls.h"
#include "game/mod_log.h"
#include "game/mod_media.h"
#include "game/mod_player.h"
#include "game/mod_radio.h"
#include "game/mod_scale.h"
#include "game/mod_world.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include "core/log.h"
#include "host.h"

#ifndef MC3DR_MOD_HOST_TEST
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_vehicle.h"
#include "game/mod_hud.h"
#include "game/touch_context.h"
#endif

namespace game::mods::lua {

thread_local X86Context* tl_guest_ctx = nullptr;
thread_local uint8_t* tl_guest_base = nullptr;

namespace {

namespace fs = std::filesystem;
using logx::Level;

constexpr char kSdkVersion[] = "0.1.34";
constexpr const char* kVehicleClasses[] = {"Tuner", "Luxury", "Exotic", "SUV", "Muscle", "Chopper", "SportBike"};
constexpr int kMaxInstructionsPerCall = 2000000;
constexpr size_t kMaxButtonsTotal = 16u;
constexpr size_t kMaxButtonsPerMod = 4u;
constexpr size_t kMaxScriptBytes = 512u << 10;
constexpr size_t kMaxReadFileBytes = 512u << 10;

struct ButtonEntry {
    std::string mod_folder;
    std::string mod_name;
    std::string label;
    int lua_ref = LUA_NOREF;
};

struct EventEntry {
    std::string mod_folder;
    int lua_ref = LUA_NOREF;
};

struct ModContext {
    std::string folder;
    std::string name;
    std::string dir;
    std::string version;
    std::string author;
    size_t button_count = 0u;
    float special_mult = 1.0f;
    float ai_ratio_mult = 1.0f;
    float rubberband_mult = 1.0f;
    bool has_car_tweaks = false;
};

std::mutex g_lua_mu;
lua_State* g_L = nullptr;
std::vector<ModContext> g_contexts;
std::vector<ButtonEntry> g_buttons;
std::unordered_map<std::string, std::vector<EventEntry>> g_events;
std::atomic<bool> g_has_tick{false};
std::atomic<bool> g_has_main_menu{false};
std::atomic<bool> g_has_race_start{false};
std::atomic<bool> g_has_radio_track{false};

void WriteModLogByFolder(const std::string& folder, Level level, const std::string& msg) {
    for (const auto& ctx : g_contexts) {
        if (ctx.folder == folder) {
            WriteModLog(ctx.dir, level, msg);
            return;
        }
    }
}

void InstructionTimeoutHook(lua_State* L, lua_Debug*) {
    luaL_error(L, "mod script exceeded instruction limit");
}

void ResetCallHook(lua_State* L) {
    lua_sethook(L, InstructionTimeoutHook, LUA_MASKCOUNT, kMaxInstructionsPerCall);
}

void ClearCallHook(lua_State* L) {
    lua_sethook(L, nullptr, 0, 0);
}

ModContext* GetUpvalueContext(lua_State* L, int idx) {
    return static_cast<ModContext*>(lua_touserdata(L, lua_upvalueindex(idx)));
}

void SyncEventFlagsLocked() {
    g_has_tick.store(g_events.count("tick") > 0u, std::memory_order_relaxed);
    g_has_main_menu.store(g_events.count("main_menu") > 0u, std::memory_order_relaxed);
    g_has_race_start.store(g_events.count("race_start") > 0u, std::memory_order_relaxed);
    g_has_radio_track.store(g_events.count("radio_track") > 0u, std::memory_order_relaxed);
}

void RecalcCarTweaksLocked() {
    bool any = false;
    float sp = 1.0f;
    float ai = 1.0f;
    float rb = 1.0f;
    for (const auto& ctx : g_contexts) {
        if (!ctx.has_car_tweaks) continue;
        any = true;
        sp *= ctx.special_mult;
        ai *= ctx.ai_ratio_mult;
        rb *= ctx.rubberband_mult;
    }
    game::mods::ApplyScriptCarTweaks(sp, ai, rb, any);
}

std::string JoinArgs(lua_State* L, int start_idx) {
    const int n = lua_gettop(L);
    std::string out;
    for (int i = start_idx; i <= n; ++i) {
        if (i > start_idx) out.push_back(' ');
        size_t len = 0;
        const char* s = luaL_tolstring(L, i, &len);
        if (s) out.append(s, len);
        lua_pop(L, 1);
    }
    return out;
}

int LuaLog(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    if (ctx) WriteModLog(ctx->dir, Level::Info, JoinArgs(L, 1));
    return 0;
}

int LuaWarn(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    if (ctx) WriteModLog(ctx->dir, Level::Warn, JoinArgs(L, 1));
    return 0;
}

int LuaError(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    if (ctx) WriteModLog(ctx->dir, Level::Error, JoinArgs(L, 1));
    return 0;
}

int LuaModName(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    lua_pushstring(L, ctx ? ctx->name.c_str() : "");
    return 1;
}

int LuaModFolder(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    lua_pushstring(L, ctx ? ctx->folder.c_str() : "");
    return 1;
}

int LuaModDir(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    lua_pushstring(L, ctx ? ctx->dir.c_str() : "");
    return 1;
}

int LuaModVersion(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    lua_pushstring(L, ctx ? ctx->version.c_str() : "");
    return 1;
}

int LuaModAuthor(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    lua_pushstring(L, ctx ? ctx->author.c_str() : "");
    return 1;
}

bool IsSafeRelativePath(const std::string& rel) {
    if (rel.empty() || rel.find('\0') != std::string::npos) return false;
    if (rel[0] == '/' || rel[0] == '\\') return false;
    if (rel.find("..") != std::string::npos) return false;
    if (rel.find(':') != std::string::npos) return false;
    return true;
}

int LuaModReadFile(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const char* rel_c = luaL_checkstring(L, 1);
    const std::string rel(rel_c ? rel_c : "");
    if (!ctx || !IsSafeRelativePath(rel)) {
        lua_pushnil(L);
        lua_pushliteral(L, "invalid relative path");
        return 2;
    }
    const fs::path full = fs::path(ctx->dir) / rel;
    std::error_code ec;
    if (!fs::is_regular_file(full, ec) || ec) {
        lua_pushnil(L);
        lua_pushliteral(L, "file not found");
        return 2;
    }
    const uintmax_t fsize = fs::file_size(full, ec);
    if (ec || fsize > kMaxReadFileBytes) {
        lua_pushnil(L);
        lua_pushliteral(L, "file too large or unreadable");
        return 2;
    }
    std::ifstream in(full, std::ios::binary);
    if (!in) {
        lua_pushnil(L);
        lua_pushliteral(L, "open failed");
        return 2;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string data = ss.str();
    lua_pushlstring(L, data.data(), data.size());
    return 1;
}

int SaveModFile(lua_State* L, const char* filename) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    size_t len = 0;
    const char* data = luaL_checklstring(L, 1, &len);
    if (!ctx || !data || len > (64u << 10)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / filename;
    std::error_code ec;
    if (fs::is_symlink(full, ec)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const fs::path tmp = fs::path(ctx->dir) / (std::string(".") + filename + ".tmp");
    if (fs::is_symlink(tmp, ec)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
        lua_pushboolean(L, 0);
        return 1;
    }
    out.write(data, static_cast<std::streamsize>(len));
    out.flush();
    const bool ok = out.good();
    out.close();
    if (!ok) {
        fs::remove(tmp, ec);
        lua_pushboolean(L, 0);
        return 1;
    }
    fs::rename(tmp, full, ec);
    if (ec) {
        fs::remove(tmp, ec);
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, 1);
    return 1;
}

int LoadModFile(lua_State* L, const char* filename) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    if (!ctx) {
        lua_pushnil(L);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / filename;
    std::error_code ec;
    if (fs::is_symlink(full, ec) || !fs::is_regular_file(full, ec) || ec) {
        lua_pushnil(L);
        return 1;
    }
    const uintmax_t fsize = fs::file_size(full, ec);
    if (ec || fsize > (64u << 10)) {
        lua_pushnil(L);
        return 1;
    }
    std::ifstream in(full, std::ios::binary);
    if (!in) {
        lua_pushnil(L);
        return 1;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string data = ss.str();
    lua_pushlstring(L, data.data(), data.size());
    return 1;
}

int LuaModSaveData(lua_State* L) { return SaveModFile(L, "save.dat"); }
int LuaModLoadData(lua_State* L) { return LoadModFile(L, "save.dat"); }
int LuaModSaveSaves(lua_State* L) { return SaveModFile(L, "saves.dat"); }
int LuaModLoadSaves(lua_State* L) { return LoadModFile(L, "saves.dat"); }

// Sandboxed require() scoped strictly inside the calling mod's folder (supports multi-file Lua & TypeScriptToLua output).
int LuaRequire(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const int env_idx = lua_upvalueindex(2);
    const char* mod_c = luaL_checkstring(L, 1);
    if (!ctx || !mod_c || mod_c[0] == '\0') {
        return luaL_error(L, "require: invalid module name");
    }
    std::string rel = mod_c;
    std::replace(rel.begin(), rel.end(), '.', '/');
    if (rel.size() < 4 || rel.compare(rel.size() - 4, 4, ".lua") != 0) {
        rel += ".lua";
    }
    if (!IsSafeRelativePath(rel)) {
        return luaL_error(L, "require: unsafe module path '%s'", mod_c);
    }

    const std::string cache_key = "_mc3_mod:" + ctx->folder + "/" + rel;
    lua_getfield(L, LUA_REGISTRYINDEX, cache_key.c_str());
    if (!lua_isnil(L, -1)) {
        return 1;
    }
    lua_pop(L, 1);

    const fs::path full = fs::path(ctx->dir) / rel;
    std::error_code ec;
    if (!fs::is_regular_file(full, ec) || ec) {
        return luaL_error(L, "require: module '%s' not found", mod_c);
    }
    const uintmax_t fsize = fs::file_size(full, ec);
    if (ec || fsize == 0u || fsize > kMaxScriptBytes) {
        return luaL_error(L, "require: module '%s' unreadable or too large", mod_c);
    }
    std::ifstream in(full, std::ios::binary);
    if (!in) {
        return luaL_error(L, "require: failed to open '%s'", mod_c);
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string code = ss.str();

    const std::string chunk_name = "@" + ctx->folder + "/" + rel;
    if (luaL_loadbufferx(L, code.data(), code.size(), chunk_name.c_str(), "t") != LUA_OK) {
        return lua_error(L);
    }
    lua_pushvalue(L, env_idx);
    lua_setupvalue(L, -2, 1);
    lua_call(L, 0, 1);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, LUA_REGISTRYINDEX, cache_key.c_str());
    return 1;
}

int LuaOn(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const char* ev_c = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const std::string ev(ev_c ? ev_c : "");
    if (ev.empty()) {
        return luaL_error(L, "event name cannot be empty");
    }
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    g_events[ev].push_back(EventEntry{ctx ? ctx->folder : "", ref});
    SyncEventFlagsLocked();
    return 0;
}

int LuaMenuAddButton(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const char* label_c = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const std::string label(label_c ? label_c : "");
    if (!ctx || label.empty()) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (g_buttons.size() >= kMaxButtonsTotal || ctx->button_count >= kMaxButtonsPerMod) {
        WriteModLog(ctx->dir, Level::Warn, "menu.add_button ignored (limit reached)");
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    g_buttons.push_back(ButtonEntry{ctx->folder, ctx->name, label, ref});
    ctx->button_count += 1u;
    WriteModLog(ctx->dir, Level::Info, "registered Main Menu button \"" + label + "\"");
    lua_pushboolean(L, 1);
    return 1;
}

int LuaCarSetSpecialMult(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const float v = std::clamp(static_cast<float>(luaL_checknumber(L, 1)), 0.1f, 5.0f);
    if (ctx) {
        ctx->special_mult = v;
        ctx->has_car_tweaks = true;
        RecalcCarTweaksLocked();
    }
    return 0;
}

int LuaCarSetAiRatioMult(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const float v = std::clamp(static_cast<float>(luaL_checknumber(L, 1)), 0.1f, 4.0f);
    if (ctx) {
        ctx->ai_ratio_mult = v;
        ctx->has_car_tweaks = true;
        RecalcCarTweaksLocked();
    }
    return 0;
}

int LuaCarSetRubberbandMult(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const float v = std::clamp(static_cast<float>(luaL_checknumber(L, 1)), 0.0f, 3.0f);
    if (ctx) {
        ctx->rubberband_mult = v;
        ctx->has_car_tweaks = true;
        RecalcCarTweaksLocked();
    }
    return 0;
}

int LuaCurrentVehicleId(lua_State* L) {
    int id = cars::CurrentVehicleId();
    if (id < 0) lua_pushnil(L);
    else lua_pushinteger(L, id);
    return 1;
}

int LuaCarSetDetail(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    const char* detail = luaL_checkstring(L, 2);
    const bool enabled = lua_toboolean(L, 3) != 0;
    lua_pushboolean(L, ctx && cars::SetDetail(ctx->folder, vehicle, detail, enabled));
    return 1;
}

int LuaCarSetDetailPosition(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    const char* detail = luaL_checkstring(L, 2);
    const float x = static_cast<float>(luaL_checknumber(L, 3));
    const float y = static_cast<float>(luaL_checknumber(L, 4));
    const float z = static_cast<float>(luaL_checknumber(L, 5));
    lua_pushboolean(L, ctx && cars::SetDetailPosition(ctx->folder, vehicle, detail, x, y, z));
    return 1;
}

int LuaCarSetExhaustPosition(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
    lua_pushboolean(L, ctx && cars::SetExhaustPosition(ctx->folder, vehicle, x, y, z));
    return 1;
}

bool ParseFlameEntry(lua_State* L, int index, cars::ExhaustFlame& flame, std::string& error) {
    index = lua_absindex(L, index);
    auto optNum = [&](const char* key, float fallback) -> float {
        const int t = lua_getfield(L, index, key);
        float value = fallback;
        if (t == LUA_TNUMBER) value = static_cast<float>(lua_tonumber(L, -1));
        else if (t != LUA_TNIL) error = std::string("nitro flame ") + key + " must be a number";
        lua_pop(L, 1);
        return value;
    };
    auto reqNum = [&](const char* key) -> float {
        const int t = lua_getfield(L, index, key);
        float value = NAN;
        if (t == LUA_TNUMBER) value = static_cast<float>(lua_tonumber(L, -1));
        else error = std::string("nitro flame ") + key + " must be a number";
        lua_pop(L, 1);
        return value;
    };
    flame.x = reqNum("x");
    flame.y = reqNum("y");
    flame.z = reqNum("z");
    flame.dx = optNum("dx", 0.0f);
    flame.dy = optNum("dy", 0.0f);
    flame.dz = optNum("dz", 1.0f);
    return error.empty();
}

int LuaCarSetNitroFlamePosition(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
    const float dx = static_cast<float>(luaL_optnumber(L, 5, 0.0));
    const float dy = static_cast<float>(luaL_optnumber(L, 6, 0.0));
    const float dz = static_cast<float>(luaL_optnumber(L, 7, 1.0));
    lua_pushboolean(L, ctx && cars::SetNitroFlamePosition(ctx->folder, vehicle, x, y, z, dx, dy, dz));
    return 1;
}

int LuaCarSetNitroFlamePositions(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    const size_t total = lua_rawlen(L, 2);
    if (!ctx || total > cars::kMaxExhaustFlames) {
        lua_pushboolean(L, 0);
        return 1;
    }
    std::vector<cars::ExhaustFlame> flames;
    flames.reserve(total);
    std::string error;
    for (size_t n = 1; n <= total; ++n) {
        if (lua_rawgeti(L, 2, n) != LUA_TTABLE) {
            lua_pop(L, 1);
            lua_pushboolean(L, 0);
            return 1;
        }
        cars::ExhaustFlame flame;
        const bool ok = ParseFlameEntry(L, -1, flame, error);
        lua_pop(L, 1);
        if (!ok) {
            lua_pushboolean(L, 0);
            return 1;
        }
        flames.push_back(flame);
    }
    lua_pushboolean(L, cars::SetNitroFlamePositions(ctx->folder, vehicle, std::move(flames)));
    return 1;
}

bool ParseBloomConfig(lua_State* L, int idx, cars::BloomConfig& out, std::string& error) {
    idx = lua_absindex(L, idx);
    out = {};
    const int t = lua_type(L, idx);
    if (t == LUA_TNONE || t == LUA_TNIL) return true;
    if (t == LUA_TBOOLEAN) {
        if (!lua_toboolean(L, idx)) {
            out.active = true;
            out.power = 0.0f;
        }
        return true;
    }
    if (t != LUA_TTABLE) {
        error = "bloom must be a table, boolean, or nil";
        return false;
    }
    int tbl = idx;
    lua_getfield(L, idx, "bloom");
    const bool pushed_nested = lua_istable(L, -1);
    if (pushed_nested) {
        tbl = lua_gettop(L);
    } else if (!lua_isnil(L, -1)) {
        lua_pop(L, 1);
        error = "bloom field must be a table";
        return false;
    } else {
        lua_pop(L, 1);
    }

    out.active = true;
    auto readField = [&](const char* name, float& dst, float lo, float hi) -> bool {
        lua_getfield(L, tbl, name);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            return true;
        }
        if (!lua_isnumber(L, -1)) {
            lua_pop(L, 1);
            error = std::string("bloom.") + name + " must be a number";
            return false;
        }
        const double v = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (!std::isfinite(v) || v < lo || v > hi) {
            error = std::string("bloom.") + name + " is out of range";
            return false;
        }
        dst = static_cast<float>(v);
        return true;
    };

    const bool ok = readField("power", out.power, 0.0f, 4.0f) &&
                    readField("threshold", out.threshold, 0.0f, 1.0f) &&
                    readField("intensity", out.intensity, 0.0f, 4.0f);
    if (pushed_nested) lua_pop(L, 1);
    return ok;
}

int LuaCarSetBloom(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    cars::BloomConfig cfg;
    std::string error;
    if (!ParseBloomConfig(L, 2, cfg, error)) {
        return luaL_error(L, "%s", error.c_str());
    }
    lua_pushboolean(L, ctx && cars::SetBloom(ctx->folder, vehicle, cfg));
    return 1;
}

int LuaCarGetBloom(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    cars::BloomConfig cfg;
    if (!ctx || !cars::GetBloom(ctx->folder, vehicle, cfg)) {
        lua_pushnil(L);
        return 1;
    }
    const bool enabled = !cfg.active || cfg.power > 0.0f;
    lua_createtable(L, 0, 5);
    lua_pushboolean(L, enabled ? 1 : 0); lua_setfield(L, -2, "enabled");
    lua_pushboolean(L, cfg.active ? 1 : 0); lua_setfield(L, -2, "active");
    lua_pushnumber(L, cfg.power); lua_setfield(L, -2, "power");
    lua_pushnumber(L, cfg.threshold); lua_setfield(L, -2, "threshold");
    lua_pushnumber(L, cfg.intensity); lua_setfield(L, -2, "intensity");
    return 1;
}

int LuaCarResetBloom(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    lua_pushboolean(L, ctx && cars::ResetBloom(ctx->folder, vehicle));
    return 1;
}

bool ParseAppearanceColor(lua_State* L, int idx, std::array<float, 3>& color, std::string& error,
                          const char* label) {
    idx = lua_absindex(L, idx);
    if (!lua_istable(L, idx)) {
        error = std::string(label) + " must be a color table";
        return false;
    }
    const char* names[] = {"r", "g", "b"};
    float values[3]{};
    bool byte_range = false;
    for (int i = 0; i < 3; ++i) {
        lua_pushstring(L, names[i]);
        lua_rawget(L, idx);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_rawgeti(L, idx, i + 1);
        }
        if (lua_type(L, -1) != LUA_TNUMBER) {
            lua_pop(L, 1);
            error = std::string(label) + " requires r, g and b numbers";
            return false;
        }
        values[i] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        if (!std::isfinite(values[i]) || values[i] < 0.0f || values[i] > 255.0f) {
            error = std::string(label) + " values must be in 0..1 or 0..255";
            return false;
        }
        byte_range = byte_range || values[i] > 1.0f;
    }
    if (byte_range) {
        for (float& value : values) value /= 255.0f;
    }
    color = {values[0], values[1], values[2]};
    return true;
}

int LuaCarSetComponent(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    cars::VehicleComponent component;
    std::string error;
    auto field = [&](const char* name) { lua_pushstring(L, name); return lua_rawget(L, 2); };
    auto text = [&](const char* name, const char* fallback) {
        const int type = field(name);
        size_t size = 0;
        const char* value = type == LUA_TSTRING ? lua_tolstring(L, -1, &size) : nullptr;
        std::string result = value ? std::string(value, size) : fallback;
        if (type != LUA_TNIL && type != LUA_TSTRING) error = std::string(name) + " must be a string";
        lua_pop(L, 1);
        return result;
    };
    auto number = [&](const char* name, float fallback) {
        const int type = field(name);
        const float value = type == LUA_TNIL ? fallback : type == LUA_TNUMBER ? lua_tonumber(L, -1) : NAN;
        lua_pop(L, 1);
        return value;
    };
    component.id = text("id", ""); component.obj = text("obj", "");
    component.axes = text("axes", "x y z"); component.state = text("state", "always");
    component.units = number("units", 1);
    component.x = number("x", 0); component.y = number("y", 0); component.z = number("z", 0);
    component.yaw = number("yaw", 0); component.pitch = number("pitch", 0); component.roll = number("roll", 0);
    component.scale = number("scale", 1); component.emission = number("emission", 0);
    const int enabled = field("enabled");
    if (enabled != LUA_TNIL && enabled != LUA_TBOOLEAN) error = "enabled must be boolean";
    component.enabled = lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (field("color") != LUA_TNIL) component.has_color = ParseAppearanceColor(L, -1, component.color, error, "component color");
    lua_pop(L, 1);
    if (!IsSafeRelativePath(component.obj)) error = "component obj must be a relative path";
    const bool ok = ctx && error.empty() && cars::SetComponent(ctx->folder, vehicle, std::move(component), error);
    lua_pushboolean(L, ok);
    if (ok) lua_pushnil(L);
    else lua_pushlstring(L, error.data(), error.size());
    return 2;
}

int LuaCarRemoveComponent(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    const char* id = luaL_checkstring(L, 2);
    lua_pushboolean(L, ctx && cars::RemoveComponent(ctx->folder, vehicle, id));
    return 1;
}

bool ParseAppearanceDefinition(lua_State* L, int idx, cars::VehicleDef& def, std::string& error) {
    idx = lua_absindex(L, idx);
    if (lua_isnil(L, idx)) return true;
    if (!lua_istable(L, idx)) {
        error = "appearance must be a table";
        return false;
    }
    auto field = [&](int table, const char* name) {
        lua_pushstring(L, name);
        return lua_rawget(L, table);
    };
    auto text = [&](int table, const char* name, const std::string& fallback = "") {
        const int type = field(table,name);
        size_t size = 0;
        const char* value = type == LUA_TSTRING ? lua_tolstring(L, -1, &size) : nullptr;
        if (type != LUA_TNIL && (!value || !size || size > 512 || std::memchr(value,0,size)))
            error = std::string("invalid appearance ") + name;
        std::string out = value && size <= 512 ? std::string(value, size) : fallback;
        lua_pop(L, 1);
        return out;
    };
    auto integer = [&](int table, const char* name, int fallback, int max = 255) {
        const int type = field(table,name);
        const auto value = lua_isinteger(L, -1) ? lua_tointeger(L, -1) : -1;
        lua_pop(L, 1);
        if (type == LUA_TNIL) return fallback;
        if (value < 0 || value > max) {
            error = std::string("invalid appearance ") + name;
            return fallback;
        }
        return int(value);
    };
    auto flag = [&](int table, const char* name) {
        auto type = field(table,name);
        if (type != LUA_TBOOLEAN && type != LUA_TNIL) error = std::string(name) + " must be boolean";
        bool value = lua_toboolean(L,-1);
        lua_pop(L,1);
        return value;
    };
    def.allow_nos = flag(idx,"nos");
    def.secondary_material = integer(idx,"secondary_material",-1);
    def.tertiary_material = integer(idx,"tertiary_material",-1);
    def.secondary_name = text(idx,"secondary_name");
    def.tertiary_name = text(idx,"tertiary_name");
    if ((def.obj.empty() && (!def.secondary_name.empty() || !def.tertiary_name.empty())) ||
        (!def.obj.empty() && (def.secondary_material >= 0 || def.tertiary_material >= 0)))
        error = "use material names for OBJ, indices for mesh";
    field(idx, "textures");
    if (!lua_isnil(L, -1)) {
        if (def.obj.empty() || !lua_istable(L, -1)) {
            lua_pop(L, 1);
            error = "appearance.textures requires an OBJ and a material-to-path table";
            return false;
        }
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING ||
                !lua_rawlen(L, -2) || lua_rawlen(L, -2) > 512 || lua_rawlen(L, -1) > 512 ||
                def.base_textures.size() >= 256) {
                error = "expected up to 256 OBJ texture paths keyed by material name";
            } else {
                std::string name(lua_tostring(L, -2), lua_rawlen(L, -2));
                std::string path(lua_tostring(L, -1), lua_rawlen(L, -1));
                if (name.find('\0') != std::string::npos || !IsSafeRelativePath(path))
                    error = "invalid appearance texture name or path";
                else def.base_textures.push_back({std::move(name), std::move(path)});
            }
            if (!error.empty()) {
                lua_pop(L, 3);
                return false;
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    field(idx,"options");
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return true;
    }
    if (!lua_istable(L, -1) || lua_rawlen(L, -1) > 64) {
        lua_pop(L, 1);
        error = "appearance.options must contain up to sixty-four entries";
        return false;
    }
    const int options = lua_absindex(L, -1);
    const auto count = lua_rawlen(L, options);
    lua_pushnil(L);
    while (lua_next(L, options)) {
        if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || size_t(lua_tointeger(L, -2)) > count) {
            lua_pop(L, 3);
            error = "appearance.options must be a dense array";
            return false;
        }
        lua_pop(L, 1);
    }
    for (size_t n = 1; n <= count; ++n) {
        if (lua_rawgeti(L, options, n) != LUA_TTABLE) {
            lua_pop(L, 2);
            error = "appearance option must be a table";
            return false;
        }
        const int option = lua_absindex(L, -1);
        cars::AppearanceOption parsed;
        parsed.category = text(option,"category");
        parsed.id = text(option,"id");
        parsed.name = text(option,"name",parsed.id);
        parsed.price = integer(option,"price",0,1000000);
        parsed.bottles = integer(option, "bottles", 0, 10);
        parsed.stock = flag(option,"stock");
        parsed.material = integer(option,"material",-1);
        parsed.material_name = text(option,"material_name");
        parsed.groups = text(option,"groups");
        parsed.texture = text(option,"texture");
        if (def.obj.empty() && (!parsed.material_name.empty() || !parsed.groups.empty() || !parsed.texture.empty()))
            error = "groups, named materials and textures require OBJ";
        if (!def.obj.empty() && parsed.material >= 0) error = "use material_name for OBJ options";
        if (!parsed.texture.empty() && !IsSafeRelativePath(parsed.texture)) error = "invalid appearance texture path";
        field(option,"color");
        if (!lua_isnil(L, -1)) {
            parsed.has_color = ParseAppearanceColor(L, -1, parsed.color, error, "appearance option color");
        }
        lua_pop(L, 1);
        lua_pop(L, 1);
        if (!error.empty() || parsed.category.empty() || parsed.id.empty()) {
            if (error.empty()) error = "appearance option requires category and id";
            lua_pop(L,1);
            return false;
        }
        def.appearance_options.push_back(std::move(parsed));
    }
    lua_pop(L, 1);
    return true;
}

int LuaCarGetGarageStatus(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    cars::GarageStatus garage;
    if (!ctx || !cars::GetGarageStatus(ctx->folder, vehicle, garage)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 8);
    lua_pushstring(L, garage.id.c_str()); lua_setfield(L, -2, "id");
    lua_pushstring(L, garage.name.c_str()); lua_setfield(L, -2, "name");
    lua_pushstring(L, kVehicleClasses[garage.type]); lua_setfield(L, -2, "class");
    lua_pushinteger(L, garage.vehicle_id); lua_setfield(L, -2, "vehicle_id");
    lua_pushstring(L, garage.status); lua_setfield(L, -2, "status");
    lua_pushboolean(L, garage.selected); lua_setfield(L, -2, "selected");
    if (garage.slot) {
        lua_pushinteger(L, garage.slot); lua_setfield(L, -2, "slot");
    }
    if (!garage.physics.empty()) {
        lua_pushstring(L, garage.physics.c_str()); lua_setfield(L, -2, "physics");
    }
    return 1;
}

int LuaCarGetAppearanceOptions(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    std::vector<cars::AppearanceChoice> choices;
    if (!ctx || !cars::GetAppearanceOptions(ctx->folder, vehicle, choices)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, int(choices.size()), 0);
    int index = 1;
    for (const auto& choice : choices) {
        lua_createtable(L, 0, 7);
        lua_pushstring(L, choice.category.c_str()); lua_setfield(L, -2, "category");
        lua_pushstring(L, choice.id.c_str()); lua_setfield(L, -2, "id");
        lua_pushstring(L, choice.name.c_str()); lua_setfield(L, -2, "name");
        lua_pushinteger(L, choice.price); lua_setfield(L, -2, "price");
        lua_pushinteger(L, choice.bottles); lua_setfield(L, -2, "bottles");
        lua_pushboolean(L, choice.stock); lua_setfield(L, -2, "stock");
        lua_pushboolean(L, choice.installed); lua_setfield(L, -2, "installed");
        lua_rawseti(L, -2, index++);
    }
    return 1;
}

int LuaCarSetAppearance(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    cars::AppearanceState appearance;
    std::string error;
    const char* categories[] = {"vinyls", "livery", "spoiler", "hood", "roof", "skirt", "exhaust",
                                "wheels", "nitro", "front_bumper", "rear_bumper", "body_kit"};
    auto select = [&] {
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TSTRING ||
            lua_rawlen(L, -2) > 32 || lua_rawlen(L, -1) > 32 || appearance.selections.size() >= 64 ||
            !appearance.selections.emplace(std::string(lua_tostring(L, -2), lua_rawlen(L, -2)),
                                           std::string(lua_tostring(L, -1), lua_rawlen(L, -1))).second)
            error = "invalid or duplicate appearance option";
    };
    lua_pushnil(L);
    while (lua_next(L, 2)) {
        const auto name = lua_type(L, -2) == LUA_TSTRING && lua_rawlen(L, -2) <= 32
            ? std::string(lua_tostring(L, -2), lua_rawlen(L, -2)) : std::string{};
        if (name == "primary") {
            appearance.has_primary = ParseAppearanceColor(L, -1, appearance.primary, error, "primary");
        } else if (name == "secondary") {
            appearance.has_secondary = ParseAppearanceColor(L, -1, appearance.secondary, error, "secondary");
        } else if (name == "tertiary") {
            appearance.has_tertiary = ParseAppearanceColor(L, -1, appearance.tertiary, error, "tertiary");
        } else if (name == "nos" && lua_isinteger(L, -1) && lua_tointeger(L, -1) >= 0 && lua_tointeger(L, -1) <= 10) {
            appearance.nos = int(lua_tointeger(L, -1));
        } else if (name == "options" && lua_istable(L, -1)) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                select();
                lua_pop(L, 1);
                if (!error.empty()) { lua_pop(L, 1); break; }
            }
        } else if (std::find(std::begin(categories), std::end(categories), name) != std::end(categories)) {
            select();
        } else {
            error = "invalid appearance field";
        }
        lua_pop(L, 1);
        if (!error.empty()) { lua_pop(L, 1); break; }
    }
    lua_pushboolean(L, error.empty() && ctx && cars::SetAppearance(ctx->folder, vehicle, std::move(appearance)));
    return 1;
}

int LuaCarGetAppearance(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    cars::AppearanceState appearance;
    if (!ctx || !cars::GetAppearance(ctx->folder, vehicle, appearance)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 7);
    auto push_color = [&](const char* name, const std::array<float, 3>& color, bool present) {
        if (!present) return;
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, color[0]); lua_setfield(L, -2, "r");
        lua_pushnumber(L, color[1]); lua_setfield(L, -2, "g");
        lua_pushnumber(L, color[2]); lua_setfield(L, -2, "b");
        lua_setfield(L, -2, name);
    };
    push_color("primary", appearance.primary, appearance.has_primary);
    push_color("secondary", appearance.secondary, appearance.has_secondary);
    push_color("tertiary", appearance.tertiary, appearance.has_tertiary);
    lua_pushinteger(L, appearance.nos); lua_setfield(L, -2, "nos");
    lua_newtable(L);
    for (const auto& [category, option] : appearance.selections) {
        lua_pushlstring(L, option.data(), option.size());
        lua_setfield(L, -2, category.c_str());
    }
    lua_setfield(L, -2, "options");
    return 1;
}

int LuaCarResetAppearance(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    lua_pushboolean(L, ctx && cars::ResetAppearance(ctx->folder, vehicle));
    return 1;
}

int LuaCarResetNitroFlames(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    const char* vehicle = luaL_checkstring(L, 1);
    lua_pushboolean(L, ctx && cars::ResetNitroFlames(ctx->folder, vehicle));
    return 1;
}

int LuaCarRegisterVehicle(lua_State* L) {
    auto* ctx = GetUpvalueContext(L, 1);
    luaL_checktype(L, 1, LUA_TTABLE);
    auto field = [&](int table, const char* name) {
        table = lua_absindex(L, table);
        lua_pushstring(L, name);
        return lua_rawget(L, table);
    };
    auto text = [&](const char* name, const char* fallback = "") {
        const int type = field(1, name);
        size_t size = 0;
        const char* str = type == LUA_TSTRING ? lua_tolstring(L, -1, &size) : nullptr;
        std::string value = str ? std::string(str, size) : (type == LUA_TNIL ? fallback : "?");
        lua_pop(L, 1);
        return value;
    };
    auto integer = [&](int table, const char* name, int fallback) {
        const int type = field(table, name);
        auto n = lua_isinteger(L, -1) ? lua_tointeger(L, -1) : -2;
        lua_pop(L, 1);
        if (type == LUA_TNIL) return fallback;
        return n >= 0 && n <= 0x7FFFFFFF ? static_cast<int>(n) : -2;
    };
    auto number = [&](int table, const char* name, float fallback = NAN) {
        const int type = field(table, name);
        float n = type == LUA_TNUMBER ? static_cast<float>(lua_tonumber(L, -1)) : NAN;
        lua_pop(L, 1);
        return type == LUA_TNIL ? fallback : n;
    };
    cars::VehicleDef def;
    std::string error;
    auto tableText = [&](int table, const char* name, const char* fallback = "") {
        const int type = field(table, name);
        size_t size = 0;
        const char* str = type == LUA_TSTRING ? lua_tolstring(L, -1, &size) : nullptr;
        std::string value = str ? std::string(str, size) : (type == LUA_TNIL ? fallback : "?");
        lua_pop(L, 1);
        return value;
    };
    auto parseAttachment = [&](int table, cars::Attachment& part, const char* label) {
        table = lua_absindex(L, table);
        part.x = number(table, "x", 0);
        part.y = number(table, "y", 0);
        part.z = number(table, "z", 0);
        if (def.obj.empty()) {
            part.mesh = integer(table, "mesh", 0);
            if (field(table, "groups") != LUA_TNIL) error = std::string(label) + " mesh attachment cannot use groups";
            lua_pop(L, 1);
        } else {
            part.groups = tableText(table, "groups");
            if (part.groups == "?") error = std::string(label) + " groups must be a string";
            if (field(table, "mesh") != LUA_TNIL) error = std::string(label) + " OBJ attachment must use groups";
            lua_pop(L, 1);
        }
    };
    def.owner = ctx->folder;
    def.id = text("id");
    def.name = text("name");
    def.physics = text("physics");
    const std::string cls = text("class");
    def.type = std::find(std::begin(kVehicleClasses), std::end(kVehicleClasses), cls) - std::begin(kVehicleClasses);
    def.obj = text("obj");
    def.axes = text("axes", "x y z");
    def.units = number(1, "units", 1);
    def.paint_name = text("paint_name");
    def.body_mesh = integer(1, "body_mesh", 0);
    def.paint_material = integer(1, "paint_material", -1);
    def.offset_y = number(1, "offset_y", 0);
    if (def.name == "?" || def.name.empty()) error = "expected a display name";
    if (!def.obj.empty() && (!IsSafeRelativePath(def.obj) || def.body_mesh || def.paint_material != -1))
        error = "use a relative obj path without body_mesh or paint_material";
    if (def.obj.empty() && !def.paint_name.empty()) error = "paint_name requires obj";
    const std::string customization = text("customization", "none");
    const bool appearance_declared = field(1, "appearance") != LUA_TNIL;
    if (error.empty()) ParseAppearanceDefinition(L, -1, def, error);
    lua_pop(L, 1);
    const bool has_color = def.paint_material >= 0 || !def.paint_name.empty();
    def.appearance_enabled = customization == "appearance";
    if (error.empty() && (appearance_declared != def.appearance_enabled ||
        (!appearance_declared && customization != (has_color ? "color" : "none"))))
        error = "customization must be none, color, or appearance and match the supplied fields";
    int type = field(1, "wheels");
    if (type != LUA_TNIL && (type != LUA_TTABLE || lua_rawlen(L, -1) > 8)) error = "expected up to eight wheels";
    if (type == LUA_TTABLE && error.empty()) {
        const size_t total = lua_rawlen(L, -1);
        for (size_t n = 1; n <= total; ++n) {
            if (lua_rawgeti(L, -1, n) != LUA_TTABLE) {
                lua_pop(L, 1);
                error = "expected a wheel definition";
                break;
            }
            cars::Wheel wheel;
            if (!def.obj.empty()) {
                if (field(-1, "groups") == LUA_TSTRING) wheel.groups = lua_tostring(L, -1);
                lua_pop(L, 1);
                if (wheel.groups.empty()) error = "OBJ wheels require groups";
            }
            wheel.mesh = integer(-1, "mesh", 0);
            wheel.x = number(-1, "x");
            wheel.y = number(-1, "y");
            wheel.z = number(-1, "z");
            wheel.radius = number(-1, "radius");
            const auto steer = field(-1, "steer");
            if (steer != LUA_TNIL && steer != LUA_TBOOLEAN) error = "steer must be boolean";
            wheel.steer = lua_toboolean(L, -1);
            lua_pop(L, 2);
            def.wheels.push_back(wheel);
        }
    }
    lua_pop(L, 1);
    type = field(1, "rider");
    if (type != LUA_TNIL) {
        if (type != LUA_TTABLE) {
            error = "rider must be an attachment table";
        } else {
            def.has_rider = true;
            parseAttachment(-1, def.rider, "rider");
            const int animation_type = field(-1, "animation");
            if (animation_type != LUA_TNIL) {
                if (animation_type != LUA_TTABLE) {
                    error = "rider animation must be a table";
                } else {
                    const int animation = lua_absindex(L, -1);
                    auto amplitude = [&](const char* name, float maximum) {
                        const float value = number(animation, name, 0);
                        if (!std::isfinite(value) || value < 0 || value > maximum) {
                            error = std::string("rider animation ") + name + " is out of range";
                            return 0.0f;
                        }
                        return value;
                    };
                    def.rider_animation.lean = amplitude("lean", 0.75f);
                    def.rider_animation.turn = amplitude("turn", 0.75f);
                    def.rider_animation.tuck = amplitude("tuck", 0.5f);
                    def.rider_animation.brake = amplitude("brake", 0.75f);
                }
                lua_pop(L, 1);
            } else lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    type = field(1, "details");
    if (type != LUA_TNIL && (type != LUA_TTABLE || lua_rawlen(L, -1) > 16)) {
        error = "expected up to sixteen vehicle details";
    }
    if (type == LUA_TTABLE && error.empty()) {
        const int details_table = lua_absindex(L, -1);
        const size_t total = lua_rawlen(L, details_table);
        for (size_t n = 1; n <= total; ++n) {
            if (lua_rawgeti(L, details_table, n) != LUA_TTABLE) {
                lua_pop(L, 1);
                error = "expected a vehicle detail definition";
                break;
            }
            cars::VehicleDetail detail;
            detail.id = tableText(-1, "id");
            detail.state = tableText(-1, "state", "always");
            detail.emission = number(-1, "emission", 0);
            if (detail.id == "?" || detail.state == "?") error = "detail id and state must be strings";
            parseAttachment(-1, detail.part, "detail");
            lua_pop(L, 1);
            def.details.push_back(std::move(detail));
            if (!error.empty()) break;
        }
    }
    lua_pop(L, 1);
    type = field(1, "nitro_flames");
    if (type != LUA_TNIL) {
        if (type != LUA_TTABLE || lua_rawlen(L, -1) > cars::kMaxExhaustFlames) {
            error = "expected up to eight nitro flame emitters";
        } else if (error.empty()) {
            def.has_nitro_flames = true;
            const int flames_table = lua_absindex(L, -1);
            const size_t total = lua_rawlen(L, flames_table);
            for (size_t n = 1; n <= total; ++n) {
                if (lua_rawgeti(L, flames_table, n) != LUA_TTABLE) {
                    lua_pop(L, 1);
                    error = "expected a nitro flame emitter table";
                    break;
                }
                cars::ExhaustFlame flame;
                ParseFlameEntry(L, -1, flame, error);
                lua_pop(L, 1);
                def.nitro_flames.push_back(flame);
                if (!error.empty()) break;
            }
        }
    }
    lua_pop(L, 1);
    type = field(1, "bloom");
    if (type != LUA_TNIL && error.empty()) {
        ParseBloomConfig(L, -1, def.bloom, error);
    }
    lua_pop(L, 1);
    uint32_t number_id = 0;
    if (!error.empty() || !cars::Register(std::move(def), ctx->dir, error, number_id)) {
        WriteModLog(ctx->dir, Level::Warn, "register_vehicle: " + error);
        lua_pushnil(L);
        lua_pushlstring(L, error.data(), error.size());
        return 2;
    }
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    lua_pushinteger(L, number_id);
    return 3;
}

int LuaWorldCityId(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t rs = game::safe_mem::Read32(0x0053F2E0u, 0u);
    if (rs && game::safe_mem::CanAccess(rs, 4u)) {
        const int32_t cid = static_cast<int32_t>(game::safe_mem::Read32(rs, 0u));
        lua_pushinteger(L, cid);
        return 1;
    }
#else
    (void)L;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaWorldCityName(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t rs = game::safe_mem::Read32(0x0053F2E0u, 0u);
    const int32_t cid = (rs && game::safe_mem::CanAccess(rs, 4u))
                            ? static_cast<int32_t>(game::safe_mem::Read32(rs, 0u))
                            : -1;
    switch (cid) {
        case 0: lua_pushliteral(L, "San Diego"); break;
        case 1: lua_pushliteral(L, "Atlanta"); break;
        case 2: lua_pushliteral(L, "Detroit"); break;
        case 3: lua_pushliteral(L, "Tokyo"); break;
        default: lua_pushliteral(L, ""); break;
    }
#else
    lua_pushliteral(L, "");
#endif
    return 1;
}

int LuaWorldInGameplay(lua_State* L) {
#ifndef MC3DR_MOD_HOST_TEST
    const auto& tel = game::Telemetry();
    const bool ok =
        (static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) == game::UiContext::Gameplay) &&
        !tel.in_game_pause.load(std::memory_order_relaxed) &&
        !tel.in_city_map.load(std::memory_order_relaxed) &&
        !tel.in_save_screen.load(std::memory_order_relaxed);
    lua_pushboolean(L, ok ? 1 : 0);
#else
    lua_pushboolean(L, 0);
#endif
    return 1;
}

int LuaWorldLoadMesh(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    size_t size = 0;
    const char* rel_c = luaL_checklstring(L, 1, &size);
    const std::string rel(rel_c, size);
    if (!ctx || !IsSafeRelativePath(rel)) {
        if (ctx) WriteModLog(ctx->dir, Level::Warn, "load_mesh: invalid relative path");
        lua_pushnil(L);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / rel;
    uint32_t mesh_id = 0u;
    if (world::LoadMesh(full.string(), mesh_id, ctx->dir)) {
        lua_pushinteger(L, static_cast<lua_Integer>(mesh_id));
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int LuaWorldSpawnMesh(lua_State* L) {
    const uint32_t mesh_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
    const float scale = static_cast<float>(luaL_optnumber(L, 5, 1.0));
    const float spin = static_cast<float>(luaL_optnumber(L, 6, 1.8));
    const float bob = static_cast<float>(luaL_optnumber(L, 7, 0.14));
    const int32_t city_id = static_cast<int32_t>(luaL_optinteger(L, 8, -1));
    uint32_t inst_id = 0u;
    if (game::mods::world::SpawnMesh(mesh_id, x, y, z, scale, spin, bob, city_id, inst_id)) {
        lua_pushinteger(L, static_cast<lua_Integer>(inst_id));
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int LuaWorldSpawnMeshScaled(lua_State* L) {
    const uint32_t mesh_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
    const float scale_x = static_cast<float>(luaL_checknumber(L, 5));
    const float scale_y = static_cast<float>(luaL_checknumber(L, 6));
    const float scale_z = static_cast<float>(luaL_checknumber(L, 7));
    const float spin = static_cast<float>(luaL_optnumber(L, 8, 1.8));
    const float bob = static_cast<float>(luaL_optnumber(L, 9, 0.14));
    const int32_t city_id = static_cast<int32_t>(luaL_optinteger(L, 10, -1));
    uint32_t inst_id = 0u;
    if (world::SpawnMeshScaled(mesh_id, x, y, z, scale_x, scale_y, scale_z,
                               spin, bob, city_id, inst_id)) {
        lua_pushinteger(L, static_cast<lua_Integer>(inst_id));
        return 1;
    }
    lua_pushnil(L);
    return 1;
}

int LuaWorldSetMeshScale(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float scale_x = static_cast<float>(luaL_checknumber(L, 2));
    const float scale_y = static_cast<float>(luaL_checknumber(L, 3));
    const float scale_z = static_cast<float>(luaL_checknumber(L, 4));
    lua_pushboolean(L, world::SetMeshScale(inst_id, scale_x, scale_y, scale_z));
    return 1;
}

int LuaWorldSetMeshPos(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
    lua_pushboolean(L, world::SetMeshPos(inst_id, x, y, z));
    return 1;
}

int LuaWorldSetMeshVisible(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const bool vis = lua_toboolean(L, 2) != 0;
    lua_pushboolean(L, world::SetMeshVisible(inst_id, vis));
    return 1;
}

int LuaWorldRemoveMesh(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    lua_pushboolean(L, world::RemoveMesh(inst_id));
    return 1;
}

int LuaWorldClearMeshes(lua_State* L) {
    (void)L;
    world::ClearAll(true);
    return 0;
}

int LuaWorldSnapGround(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float z = static_cast<float>(luaL_checknumber(L, 2));
    const float top_y = static_cast<float>(luaL_optnumber(L, 3, 22.0));
    const float bot_y = static_cast<float>(luaL_optnumber(L, 4, -20.0));
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && tl_guest_base && std::isfinite(x) && std::isfinite(z)) {
        float y = 0.0f;
        if (game::cheats::ProbeWorldGroundY(*tl_guest_ctx, tl_guest_base, x, z, top_y, bot_y, y)) {
            lua_pushnumber(L, y);
            return 1;
        }
    }
#else
    (void)x; (void)z; (void)top_y; (void)bot_y;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaWorldSpawnPickupFx(lua_State* L) {
    const float x = static_cast<float>(luaL_checknumber(L, 1));
    const float y = static_cast<float>(luaL_checknumber(L, 2));
    const float z = static_cast<float>(luaL_checknumber(L, 3));
    const float ground_y = static_cast<float>(luaL_optnumber(L, 4, static_cast<double>(y) - 1.15));
    bool ok = false;
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && tl_guest_base) {
        ok = game::mods::world::SpawnCollectibleParticles(*tl_guest_ctx, tl_guest_base,
                                                          x, y, z, ground_y);
    }
#else
    (void)x; (void)y; (void)z; (void)ground_y;
#endif
    lua_pushboolean(L, ok ? 1 : 0);
    return 1;
}

int LuaWorldGetFlarePositions(lua_State* L) {
    lua_newtable(L);
#ifndef MC3DR_MOD_HOST_TEST
    const uint32_t hookmen_wrap = game::safe_mem::Read32(0x00533E24u, 0u);
    const uint32_t hookmen_va = hookmen_wrap ? game::safe_mem::Read32(hookmen_wrap + 0x04u, 0u) : 0u;
    if (hookmen_va && game::safe_mem::CanAccess(hookmen_va + 0x24u, 8u)) {
        const uint32_t cnt = std::min<uint32_t>(game::safe_mem::Read32(hookmen_va + 0x24u, 0u), 16u);
        const uint32_t flares_arr = game::safe_mem::Read32(hookmen_va + 0x28u, 0u);
        int out_idx = 1;
        if (flares_arr) {
            for (uint32_t slot = 0u; slot < cnt; ++slot) {
                const uint32_t pos_va = flares_arr + slot * 0x120u + 0xFCu;
                if (!game::safe_mem::CanAccess(pos_va, 12u)) continue;
                const float wx = game::safe_mem::ReadF32(pos_va + 0x00u, 0.0f);
                const float wy = game::safe_mem::ReadF32(pos_va + 0x04u, 0.0f);
                const float wz = game::safe_mem::ReadF32(pos_va + 0x08u, 0.0f);
                if (!std::isfinite(wx) || !std::isfinite(wy) || !std::isfinite(wz)) continue;
                if (wx == 0.0f && wy == 0.0f && wz == 0.0f) continue;
                lua_createtable(L, 0, 3);
                lua_pushnumber(L, wx); lua_setfield(L, -2, "x");
                lua_pushnumber(L, wy); lua_setfield(L, -2, "y");
                lua_pushnumber(L, wz); lua_setfield(L, -2, "z");
                lua_rawseti(L, -2, out_idx++);
            }
        }
    }
#endif
    return 1;
}

void PushCtxFn(lua_State* L, lua_CFunction fn, ModContext* ctx) {
    lua_pushlightuserdata(L, ctx);
    lua_pushcclosure(L, fn, 1);
}

void CopyGlobal(lua_State* L, int env_idx, const char* name) {
    lua_getglobal(L, name);
    lua_setfield(L, env_idx, name);
}

void PushSandboxedEnv(lua_State* L, ModContext* ctx) {
    lua_newtable(L);
    const int env = lua_gettop(L);

    // Safe standard globals (no io/os/package/debug shell access)
    const char* safe_globals[] = {
        "assert", "error", "ipairs", "next", "pairs", "pcall", "xpcall",
        "select", "tonumber", "tostring", "type", "setmetatable", "getmetatable",
        "rawget", "rawset", "rawequal", "rawlen",
        "math", "string", "table", "utf8",
    };
    for (const char* g : safe_globals) {
        CopyGlobal(L, env, g);
    }

    // Route print() into game log tagged with mod folder
    PushCtxFn(L, LuaLog, ctx);
    lua_setfield(L, env, "print");

    // Sandboxed require() scoped strictly to this mod's folder
    lua_pushlightuserdata(L, ctx);
    lua_pushvalue(L, env);
    lua_pushcclosure(L, LuaRequire, 2);
    lua_setfield(L, env, "require");

    // mc3 SDK namespace
    lua_newtable(L);
    lua_pushstring(L, kSdkVersion);
    lua_setfield(L, -2, "version");
    PushCtxFn(L, LuaLog, ctx);   lua_setfield(L, -2, "log");
    PushCtxFn(L, LuaWarn, ctx);  lua_setfield(L, -2, "warn");
    PushCtxFn(L, LuaError, ctx); lua_setfield(L, -2, "error");
    PushCtxFn(L, LuaOn, ctx);    lua_setfield(L, -2, "on");

    // mc3.mod
    lua_newtable(L);
    PushCtxFn(L, LuaModName, ctx);     lua_setfield(L, -2, "name");
    PushCtxFn(L, LuaModFolder, ctx);   lua_setfield(L, -2, "folder");
    PushCtxFn(L, LuaModDir, ctx);      lua_setfield(L, -2, "dir");
    PushCtxFn(L, LuaModVersion, ctx);  lua_setfield(L, -2, "version");
    PushCtxFn(L, LuaModAuthor, ctx);   lua_setfield(L, -2, "author");
    PushCtxFn(L, LuaModReadFile, ctx); lua_setfield(L, -2, "read_file");
    PushCtxFn(L, LuaModSaveData, ctx);  lua_setfield(L, -2, "save_data");
    PushCtxFn(L, LuaModLoadData, ctx);  lua_setfield(L, -2, "load_data");
    PushCtxFn(L, LuaModSaveSaves, ctx); lua_setfield(L, -2, "save_saves");
    PushCtxFn(L, LuaModLoadSaves, ctx); lua_setfield(L, -2, "load_saves");
    lua_setfield(L, -2, "mod");

    // mc3.menu
    lua_newtable(L);
    PushCtxFn(L, LuaMenuAddButton, ctx); lua_setfield(L, -2, "add_button");
    lua_setfield(L, -2, "menu");

    // mc3.ui
    lua_newtable(L);
    RegisterUiFunctions(L);
    lua_setfield(L, -2, "ui");

    // mc3.car
    lua_newtable(L);
    RegisterCarFunctions(L);
    lua_pushcfunction(L, LuaCurrentVehicleId); lua_setfield(L, -2, "current_vehicle_id");
    PushCtxFn(L, LuaCarGetGarageStatus, ctx); lua_setfield(L, -2, "get_garage_status");
    PushCtxFn(L, LuaCarSetComponent, ctx); lua_setfield(L, -2, "set_component");
    PushCtxFn(L, LuaCarRemoveComponent, ctx); lua_setfield(L, -2, "remove_component");
    PushCtxFn(L, LuaCarSetDetail, ctx); lua_setfield(L, -2, "set_detail");
    PushCtxFn(L, LuaCarSetDetailPosition, ctx); lua_setfield(L, -2, "set_detail_position");
    PushCtxFn(L, LuaCarSetExhaustPosition, ctx); lua_setfield(L, -2, "set_exhaust_position");
    PushCtxFn(L, LuaCarSetNitroFlamePosition, ctx); lua_setfield(L, -2, "set_nitro_flame_position");
    PushCtxFn(L, LuaCarSetNitroFlamePositions, ctx); lua_setfield(L, -2, "set_nitro_flame_positions");
    PushCtxFn(L, LuaCarResetNitroFlames, ctx); lua_setfield(L, -2, "reset_nitro_flames");
    PushCtxFn(L, LuaCarSetBloom, ctx); lua_setfield(L, -2, "set_bloom");
    PushCtxFn(L, LuaCarGetBloom, ctx); lua_setfield(L, -2, "get_bloom");
    PushCtxFn(L, LuaCarResetBloom, ctx); lua_setfield(L, -2, "reset_bloom");
    PushCtxFn(L, LuaCarSetAppearance, ctx); lua_setfield(L, -2, "set_appearance");
    PushCtxFn(L, LuaCarGetAppearance, ctx); lua_setfield(L, -2, "get_appearance");
    PushCtxFn(L, LuaCarGetAppearanceOptions, ctx); lua_setfield(L, -2, "get_appearance_options");
    PushCtxFn(L, LuaCarResetAppearance, ctx); lua_setfield(L, -2, "reset_appearance");
    PushCtxFn(L, LuaCarRegisterVehicle, ctx); lua_setfield(L, -2, "register_vehicle");
    PushCtxFn(L, LuaCarSetSpecialMult, ctx);     lua_setfield(L, -2, "set_special_recharge_mult");
    PushCtxFn(L, LuaCarSetAiRatioMult, ctx);     lua_setfield(L, -2, "set_ai_ratio_mult");
    PushCtxFn(L, LuaCarSetRubberbandMult, ctx);  lua_setfield(L, -2, "set_rubberband_mult");
    lua_setfield(L, -2, "car");

    // mc3.world
    lua_newtable(L);
    lua_pushcfunction(L, LuaWorldCityId);            lua_setfield(L, -2, "city_id");
    lua_pushcfunction(L, LuaWorldCityName);          lua_setfield(L, -2, "city_name");
    lua_pushcfunction(L, LuaWorldInGameplay);        lua_setfield(L, -2, "in_gameplay");
    PushCtxFn(L, LuaWorldLoadMesh, ctx);             lua_setfield(L, -2, "load_mesh");
    PushCtxFn(L, LuaWorldLoadMesh, ctx);             lua_setfield(L, -2, "load_obj");
    lua_pushcfunction(L, LuaWorldSpawnMesh);         lua_setfield(L, -2, "spawn_mesh");
    lua_pushcfunction(L, LuaWorldSpawnMeshScaled);   lua_setfield(L, -2, "spawn_mesh_scaled");
    lua_pushcfunction(L, LuaWorldSetMeshPos);        lua_setfield(L, -2, "set_mesh_pos");
    lua_pushcfunction(L, LuaWorldSetMeshScale);      lua_setfield(L, -2, "set_mesh_scale");
    lua_pushcfunction(L, LuaWorldSetMeshVisible);    lua_setfield(L, -2, "set_mesh_visible");
    lua_pushcfunction(L, LuaWorldRemoveMesh);        lua_setfield(L, -2, "remove_mesh");
    lua_pushcfunction(L, LuaWorldClearMeshes);       lua_setfield(L, -2, "clear_meshes");
    lua_pushcfunction(L, LuaWorldSnapGround);        lua_setfield(L, -2, "snap_ground");
    lua_pushcfunction(L, LuaWorldGetFlarePositions); lua_setfield(L, -2, "get_flare_positions");
    lua_pushcfunction(L, LuaWorldSpawnPickupFx);     lua_setfield(L, -2, "spawn_pickup_fx");
    lua_setfield(L, -2, "world");
    media::Register(L, ctx->dir);
    player::Register(L, ctx->folder, ctx->dir);
    controls::Register(L, ctx->folder, ctx->dir);

    // mc3.mem (bounds-checked guest memory access)
    lua_newtable(L);
    RegisterMemoryFunctions(L);
    lua_setfield(L, -2, "mem");

    // mc3.radio (folder-based custom radio playback)
    lua_newtable(L);
    RegisterRadioFunctions(L, ctx ? ctx->dir.c_str() : "");
    lua_setfield(L, -2, "radio");

    lua_setfield(L, env, "mc3");
}

void ShutdownLocked() {
    if (g_L) {
        lua_close(g_L);
        g_L = nullptr;
    }
    g_buttons.clear();
    g_events.clear();
    g_contexts.clear();
    SyncEventFlagsLocked();
    game::mods::ApplyScriptCarTweaks(1.0f, 1.0f, 1.0f, false);
    vehicle::SetScale({});
    cars::Clear();
    world::ClearAll();
    player::Clear();
    controls::Clear();
    media::Clear();
    radio::Shutdown();
#ifndef MC3DR_MOD_HOST_TEST
    vehicle::SetBikeNosBonus(0);
    hud::Clear();
#endif
}

void FireEventLocked(const char* event_name) {
    if (!g_L || !event_name) return;
    auto it = g_events.find(event_name);
    if (it == g_events.end() || it->second.empty()) return;
    // Copy list so callbacks registering new listeners don't invalidate iterators
    const std::vector<EventEntry> listeners = it->second;
    const bool tick = std::strcmp(event_name, "tick") == 0;
    if (tick) {
        media::BeginTick();
        player::BeginTick();
        controls::BeginTick();
    }
    for (const EventEntry& e : listeners) {
        lua_rawgeti(g_L, LUA_REGISTRYINDEX, e.lua_ref);
        if (!lua_isfunction(g_L, -1)) {
            lua_pop(g_L, 1);
            continue;
        }
        ResetCallHook(g_L);
        const int rc = lua_pcall(g_L, 0, 0, 0);
        ClearCallHook(g_L);
        if (rc != LUA_OK) {
            const char* err = lua_tostring(g_L, -1);
            if (std::strcmp(event_name, "init") == 0) cars::RemoveOwner(e.mod_folder);
            if (tick) {
                player::Cancel(e.mod_folder);
                controls::Cancel(e.mod_folder);
            }
            WriteModLogByFolder(e.mod_folder, Level::Error, std::string("error in \"") + event_name + "\" handler: " + (err ? err : "unknown error"));
            lua_pop(g_L, 1);
        }
    }
    if (tick) {
        player::EndTick();
        controls::EndTick();
        media::EndTick();
    }
}

}  // namespace

ScopedGuestTickCtx::ScopedGuestTickCtx(X86Context* ctx, uint8_t* base)
    : prev_ctx_(tl_guest_ctx), prev_base_(tl_guest_base) {
    tl_guest_ctx = ctx;
    tl_guest_base = base;
}

ScopedGuestTickCtx::~ScopedGuestTickCtx() {
    tl_guest_ctx = prev_ctx_;
    tl_guest_base = prev_base_;
}

void Shutdown() {
    std::lock_guard<std::mutex> lk(g_lua_mu);
    ShutdownLocked();
}

void LoadAll(std::vector<ModInfo>& mods) {
    std::lock_guard<std::mutex> lk(g_lua_mu);
    ShutdownLocked();

    g_L = luaL_newstate();
    if (!g_L) {
        LOGE("[ERR] mod_lua: failed to allocate Lua state");
        return;
    }
    luaL_openlibs(g_L);

    g_contexts.reserve(mods.size());
    for (ModInfo& m : mods) {
        m.script_loaded = false;
        m.menu_button_count = 0u;
        m.has_car_tweaks = false;
        if (!m.enabled) continue;
        if (!m.has_script && !m.entry_declared && m.override_count) {
            WriteModLog(m.path, Level::Info, "loaded file overrides");
            continue;
        }

        const fs::path script_path = fs::path(m.path) / m.entry;
        std::error_code ec;
        if (!fs::is_regular_file(script_path, ec) || ec) {
            WriteModLog(m.path, Level::Error, "entry script not found: " + m.entry);
            continue;
        }
        const uintmax_t sz = fs::file_size(script_path, ec);
        if (ec || sz == 0u || sz > kMaxScriptBytes) {
            WriteModLog(m.path, Level::Error, "entry script has invalid size: " + m.entry);
            continue;
        }

        std::ifstream in(script_path, std::ios::binary);
        if (!in) {
            WriteModLog(m.path, Level::Error, "failed to open entry script: " + m.entry);
            continue;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string code = ss.str();
        if (in.bad() || code.size() != sz) {
            WriteModLog(m.path, Level::Error, "failed to read entry script: " + m.entry);
            continue;
        }

        g_contexts.push_back(ModContext{
            m.folder, m.mod_name, m.path, m.version, m.author,
            0u, 1.0f, 1.0f, 1.0f, false
        });
        ModContext* ctx = &g_contexts.back();

        const std::string chunk_name = "@" + m.folder + "/" + m.entry;
        if (luaL_loadbufferx(g_L, code.data(), code.size(), chunk_name.c_str(), "t") != LUA_OK) {
            const char* err = lua_tostring(g_L, -1);
            WriteModLog(m.path, Level::Error, "syntax error in " + m.entry + ": " + (err ? err : "?"));
            lua_pop(g_L, 1);
            continue;
        }

        PushSandboxedEnv(g_L, ctx);
        lua_setupvalue(g_L, -2, 1);  // _ENV is upvalue 1 of any loaded Lua chunk

        ResetCallHook(g_L);
        const int rc = lua_pcall(g_L, 0, 0, 0);
        ClearCallHook(g_L);
        if (rc != LUA_OK) {
            const char* err = lua_tostring(g_L, -1);
            cars::RemoveOwner(m.folder);
            WriteModLog(m.path, Level::Error, "runtime error in " + m.entry + ": " + (err ? err : "?"));
            lua_pop(g_L, 1);
            continue;
        }

        m.script_loaded = true;
        WriteModLog(m.path, Level::Info, "loaded " + m.entry + " with SDK " + kSdkVersion);
        m.menu_button_count = static_cast<uint32_t>(ctx->button_count);
        m.has_car_tweaks = ctx->has_car_tweaks;
    }

    // Update has_car_tweaks flags in case init callbacks set them
    FireEventLocked("init");
    cars::FinishLoad();
    for (ModInfo& m : mods) {
        for (const auto& ctx : g_contexts) {
            if (ctx.folder == m.folder) {
                m.has_car_tweaks = ctx.has_car_tweaks;
                m.menu_button_count = static_cast<uint32_t>(ctx.button_count);
                break;
            }
        }
    }
    RecalcCarTweaksLocked();
    SyncEventFlagsLocked();
    LOGI("[OK] mod_lua: loaded %zu mod context(s), %zu menu button(s)", g_contexts.size(), g_buttons.size());
}

std::vector<ScriptButtonMeta> GetButtons() {
    std::lock_guard<std::mutex> lk(g_lua_mu);
    std::vector<ScriptButtonMeta> out;
    out.reserve(g_buttons.size());
    for (const auto& b : g_buttons) {
        out.push_back(ScriptButtonMeta{b.mod_folder, b.mod_name, b.label});
    }
    return out;
}

void TriggerButton(size_t index) {
    std::lock_guard<std::mutex> lk(g_lua_mu);
    if (!g_L || index >= g_buttons.size()) return;
    const ButtonEntry b = g_buttons[index];  // The callback can register more buttons.
    WriteModLogByFolder(b.mod_folder, Level::Info, "button clicked: \"" + b.label + "\"");
    lua_rawgeti(g_L, LUA_REGISTRYINDEX, b.lua_ref);
    if (!lua_isfunction(g_L, -1)) {
        lua_pop(g_L, 1);
        return;
    }
    ResetCallHook(g_L);
    const int rc = lua_pcall(g_L, 0, 0, 0);
    ClearCallHook(g_L);
    if (rc != LUA_OK) {
        const char* err = lua_tostring(g_L, -1);
        WriteModLogByFolder(b.mod_folder, Level::Error, "button \"" + b.label + "\" error: " + (err ? err : "?"));
        lua_pop(g_L, 1);
    }
}

bool HasListeners(const char* event_name) {
    if (!event_name) return false;
    if (std::strcmp(event_name, "tick") == 0) return g_has_tick.load(std::memory_order_relaxed);
    if (std::strcmp(event_name, "main_menu") == 0) return g_has_main_menu.load(std::memory_order_relaxed);
    if (std::strcmp(event_name, "race_start") == 0) return g_has_race_start.load(std::memory_order_relaxed);
    if (std::strcmp(event_name, "radio_track") == 0) return g_has_radio_track.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(g_lua_mu);
    return g_events.count(event_name) > 0u;
}

void FireEvent(const char* event_name) {
    if (!HasListeners(event_name)) return;
    std::lock_guard<std::mutex> lk(g_lua_mu);
    FireEventLocked(event_name);
}

}  // namespace game::mods::lua
