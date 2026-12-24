#include "game/mod_lua.h"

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
#include "game/mod_world.h"
#include "game/touch_context.h"
#endif

namespace game::mods::lua {
namespace {

namespace fs = std::filesystem;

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
thread_local X86Context* tl_guest_ctx = nullptr;
thread_local uint8_t* tl_guest_base = nullptr;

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
    const std::string msg = JoinArgs(L, 1);
    LOGI("[MOD:%s] %s", ctx ? ctx->folder.c_str() : "?", msg.c_str());
    return 0;
}

int LuaWarn(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const std::string msg = JoinArgs(L, 1);
    LOGW("[MOD:%s] %s", ctx ? ctx->folder.c_str() : "?", msg.c_str());
    return 0;
}

int LuaError(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    const std::string msg = JoinArgs(L, 1);
    LOGE("[MOD:%s] %s", ctx ? ctx->folder.c_str() : "?", msg.c_str());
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

int LuaModSaveData(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    size_t len = 0;
    const char* data = luaL_checklstring(L, 1, &len);
    if (!ctx || !data || len > (64u << 10)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / "save.dat";
    std::ofstream out(full, std::ios::binary | std::ios::trunc);
    if (!out) {
        lua_pushboolean(L, 0);
        return 1;
    }
    out.write(data, static_cast<std::streamsize>(len));
    lua_pushboolean(L, out.good() ? 1 : 0);
    return 1;
}

int LuaModLoadData(lua_State* L) {
    ModContext* ctx = GetUpvalueContext(L, 1);
    if (!ctx) {
        lua_pushnil(L);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / "save.dat";
    std::error_code ec;
    if (!fs::is_regular_file(full, ec) || ec) {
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
        LOGW("[MOD:%s] menu.add_button ignored (limit reached)", ctx->folder.c_str());
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushvalue(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    g_buttons.push_back(ButtonEntry{ctx->folder, ctx->name, label, ref});
    ctx->button_count += 1u;
    LOGI("[MOD:%s] registered Main Menu button \"%s\"", ctx->folder.c_str(), label.c_str());
    lua_pushboolean(L, 1);
    return 1;
}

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

int LuaUiBanner(lua_State* L) {
    const char* title = luaL_checkstring(L, 1);
    const char* subtitle = luaL_optstring(L, 2, "");
    const float duration = std::clamp(static_cast<float>(luaL_optnumber(L, 3, 4.0)), 0.5f, 15.0f);
    const uint32_t title_col = static_cast<uint32_t>(luaL_optinteger(L, 4, 0xFFF6C84CL));
    const uint32_t sub_col = static_cast<uint32_t>(luaL_optinteger(L, 5, 0xFFFFFFFFL));
#ifndef MC3DR_MOD_HOST_TEST
    game::mods::world::ShowNativeBanner(title ? title : "", subtitle ? subtitle : "",
                                        duration, title_col, sub_col);
#else
    (void)title; (void)subtitle; (void)duration; (void)title_col; (void)sub_col;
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
        ok = game::mods::world::TriggerCollectibleSplash(*tl_guest_ctx, tl_guest_base,
                                                         count, total, custom_text);
    }
    if (!ok) {
        const std::string fallback =
            !custom_text.empty()
                ? custom_text
                : ("COLLECTED " + std::to_string(count) + " OF " + std::to_string(total));
        game::mods::world::ShowNativeBanner(fallback, "", 3.8f, 0xFFF6C84Cu, 0xFFFFFFFFu);
    }
#else
    (void)L;
#endif
    lua_pushboolean(L, ok ? 1 : 0);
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

#ifndef MC3DR_MOD_HOST_TEST
uint32_t GetPlayerCarVa() {
    const uint32_t car_mgr = game::safe_mem::Read32(0x00558814u, 0u);
    return car_mgr ? game::safe_mem::Read32(car_mgr + 0x08u, 0u) : 0u;
}
#endif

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
    game::cheats::AirState state;
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen() && game::cheats::GetPlayerAirState(state)) {
        lua_createtable(L, 0, 8);
        lua_pushinteger(L, state.vehicle_id); lua_setfield(L, -2, "vehicle_id");
        lua_pushboolean(L, state.airborne);   lua_setfield(L, -2, "airborne");
        lua_pushnumber(L, state.dt);          lua_setfield(L, -2, "dt");
        lua_pushnumber(L, state.up_y);        lua_setfield(L, -2, "up_y");
        lua_pushnumber(L, state.rotation[0]); lua_setfield(L, -2, "rotation_x");
        lua_pushnumber(L, state.rotation[1]); lua_setfield(L, -2, "rotation_y");
        lua_pushnumber(L, state.rotation[2]); lua_setfield(L, -2, "rotation_z");
        lua_pushboolean(L, state.nitro_active); lua_setfield(L, -2, "nitro_active");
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
              game::cheats::SpinAirborne(*tl_guest_ctx, tl_guest_base, rate);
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
    ok = tl_guest_ctx && !host::IsAdvancedOptionsOpen() && game::cheats::SetAirRotationScale(scale);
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
         game::cheats::TryRewardBoost(*tl_guest_ctx, tl_guest_base);
#endif
    lua_pushboolean(L, ok);
    return 1;
}

int LuaCarAddNos(lua_State* L) {
    const auto count = std::clamp<lua_Integer>(luaL_checkinteger(L, 1), 0, 10);
    int added = 0;
#ifndef MC3DR_MOD_HOST_TEST
    if (tl_guest_ctx && !host::IsAdvancedOptionsOpen()) added = game::cheats::AddPlayerNos(static_cast<int>(count));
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
    lua_pushboolean(L, is_bike ? 1 : 0);
#else
    lua_pushboolean(L, 0);
#endif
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
    game::mods::world::SetBikeNosBonus(bonus);
    game::cheats::ApplyBikeNosBonusToCurrentPlayer();
#else
    (void)bonus;
#endif
    return 0;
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
    const char* rel_c = luaL_checkstring(L, 1);
    const std::string rel(rel_c ? rel_c : "");
#ifndef MC3DR_MOD_HOST_TEST
    if (!ctx || !IsSafeRelativePath(rel)) {
        lua_pushnil(L);
        return 1;
    }
    const fs::path full = fs::path(ctx->dir) / rel;
    uint32_t mesh_id = 0u;
    if (game::mods::world::LoadMesh(full.string(), mesh_id)) {
        lua_pushinteger(L, static_cast<lua_Integer>(mesh_id));
        return 1;
    }
#else
    (void)ctx; (void)rel;
#endif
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
#ifndef MC3DR_MOD_HOST_TEST
    uint32_t inst_id = 0u;
    if (game::mods::world::SpawnMesh(mesh_id, x, y, z, scale, spin, bob, city_id, inst_id)) {
        lua_pushinteger(L, static_cast<lua_Integer>(inst_id));
        return 1;
    }
#else
    (void)mesh_id; (void)x; (void)y; (void)z; (void)scale; (void)spin; (void)bob; (void)city_id;
#endif
    lua_pushnil(L);
    return 1;
}

int LuaWorldSetMeshPos(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const float x = static_cast<float>(luaL_checknumber(L, 2));
    const float y = static_cast<float>(luaL_checknumber(L, 3));
    const float z = static_cast<float>(luaL_checknumber(L, 4));
#ifndef MC3DR_MOD_HOST_TEST
    lua_pushboolean(L, game::mods::world::SetMeshPos(inst_id, x, y, z) ? 1 : 0);
#else
    (void)inst_id; (void)x; (void)y; (void)z;
    lua_pushboolean(L, 0);
#endif
    return 1;
}

int LuaWorldSetMeshVisible(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const bool vis = lua_toboolean(L, 2) != 0;
#ifndef MC3DR_MOD_HOST_TEST
    lua_pushboolean(L, game::mods::world::SetMeshVisible(inst_id, vis) ? 1 : 0);
#else
    (void)inst_id; (void)vis;
    lua_pushboolean(L, 0);
#endif
    return 1;
}

int LuaWorldRemoveMesh(lua_State* L) {
    const uint32_t inst_id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
#ifndef MC3DR_MOD_HOST_TEST
    lua_pushboolean(L, game::mods::world::RemoveMesh(inst_id) ? 1 : 0);
#else
    (void)inst_id;
    lua_pushboolean(L, 0);
#endif
    return 1;
}

int LuaWorldClearMeshes(lua_State* L) {
    (void)L;
#ifndef MC3DR_MOD_HOST_TEST
    game::mods::world::ClearAll();
#endif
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
    lua_pushliteral(L, "1.2");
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
    PushCtxFn(L, LuaModSaveData, ctx); lua_setfield(L, -2, "save_data");
    PushCtxFn(L, LuaModLoadData, ctx); lua_setfield(L, -2, "load_data");
    lua_setfield(L, -2, "mod");

    // mc3.menu
    lua_newtable(L);
    PushCtxFn(L, LuaMenuAddButton, ctx); lua_setfield(L, -2, "add_button");
    lua_setfield(L, -2, "menu");

    // mc3.ui
    lua_newtable(L);
    lua_pushcfunction(L, LuaUiDialog);            lua_setfield(L, -2, "dialog");
    lua_pushcfunction(L, LuaUiToast);             lua_setfield(L, -2, "toast");
    lua_pushcfunction(L, LuaUiBanner);            lua_setfield(L, -2, "banner");
    lua_pushcfunction(L, LuaUiCollectibleSplash); lua_setfield(L, -2, "collectible_splash");
    lua_setfield(L, -2, "ui");

    // mc3.car
    lua_newtable(L);
    lua_pushcfunction(L, LuaCarWeightTransferHeld); lua_setfield(L, -2, "weight_transfer_held");
    lua_pushcfunction(L, LuaCarGetAirState);        lua_setfield(L, -2, "get_air_state");
    lua_pushcfunction(L, LuaCarSpinAirborne);       lua_setfield(L, -2, "spin_airborne");
    lua_pushcfunction(L, LuaCarScaleAirRotation);   lua_setfield(L, -2, "scale_air_rotation");
    lua_pushcfunction(L, LuaCarTryRewardBoost);     lua_setfield(L, -2, "try_reward_boost");
    lua_pushcfunction(L, LuaCarAddNos);             lua_setfield(L, -2, "add_nos");
    PushCtxFn(L, LuaCarSetSpecialMult, ctx);     lua_setfield(L, -2, "set_special_recharge_mult");
    PushCtxFn(L, LuaCarSetAiRatioMult, ctx);     lua_setfield(L, -2, "set_ai_ratio_mult");
    PushCtxFn(L, LuaCarSetRubberbandMult, ctx);  lua_setfield(L, -2, "set_rubberband_mult");
    lua_pushcfunction(L, LuaCarGetPlayerPos);    lua_setfield(L, -2, "get_player_pos");
    lua_pushcfunction(L, LuaCarGetSpecialFill);  lua_setfield(L, -2, "get_special_fill");
    lua_pushcfunction(L, LuaCarSetSpecialFill);  lua_setfield(L, -2, "set_special_fill");
    lua_pushcfunction(L, LuaCarRefillNos);       lua_setfield(L, -2, "refill_nos");
    lua_pushcfunction(L, LuaCarIsBike);          lua_setfield(L, -2, "is_bike");
    lua_pushcfunction(L, LuaCarGetNos);          lua_setfield(L, -2, "get_nos");
    lua_pushcfunction(L, LuaCarSetBikeNosBonus); lua_setfield(L, -2, "set_bike_nos_bonus");
    lua_setfield(L, -2, "car");

    // mc3.world
    lua_newtable(L);
    lua_pushcfunction(L, LuaWorldCityId);            lua_setfield(L, -2, "city_id");
    lua_pushcfunction(L, LuaWorldCityName);          lua_setfield(L, -2, "city_name");
    lua_pushcfunction(L, LuaWorldInGameplay);        lua_setfield(L, -2, "in_gameplay");
    PushCtxFn(L, LuaWorldLoadMesh, ctx);             lua_setfield(L, -2, "load_mesh");
    PushCtxFn(L, LuaWorldLoadMesh, ctx);             lua_setfield(L, -2, "load_obj");
    lua_pushcfunction(L, LuaWorldSpawnMesh);         lua_setfield(L, -2, "spawn_mesh");
    lua_pushcfunction(L, LuaWorldSetMeshPos);        lua_setfield(L, -2, "set_mesh_pos");
    lua_pushcfunction(L, LuaWorldSetMeshVisible);    lua_setfield(L, -2, "set_mesh_visible");
    lua_pushcfunction(L, LuaWorldRemoveMesh);        lua_setfield(L, -2, "remove_mesh");
    lua_pushcfunction(L, LuaWorldClearMeshes);       lua_setfield(L, -2, "clear_meshes");
    lua_pushcfunction(L, LuaWorldSnapGround);        lua_setfield(L, -2, "snap_ground");
    lua_pushcfunction(L, LuaWorldGetFlarePositions); lua_setfield(L, -2, "get_flare_positions");
    lua_pushcfunction(L, LuaWorldSpawnPickupFx);     lua_setfield(L, -2, "spawn_pickup_fx");
    lua_setfield(L, -2, "world");

    // mc3.mem (bounds-checked guest memory access)
    lua_newtable(L);
    lua_pushcfunction(L, LuaMemReadU8);   lua_setfield(L, -2, "read_u8");
    lua_pushcfunction(L, LuaMemReadU32);  lua_setfield(L, -2, "read_u32");
    lua_pushcfunction(L, LuaMemReadF32);  lua_setfield(L, -2, "read_f32");
    lua_pushcfunction(L, LuaMemWriteU8);  lua_setfield(L, -2, "write_u8");
    lua_pushcfunction(L, LuaMemWriteU32); lua_setfield(L, -2, "write_u32");
    lua_pushcfunction(L, LuaMemWriteF32); lua_setfield(L, -2, "write_f32");
    lua_setfield(L, -2, "mem");

    lua_setfield(L, env, "mc3");
}

void ShutdownLocked() {
    g_buttons.clear();
    g_events.clear();
    g_contexts.clear();
    SyncEventFlagsLocked();
    game::mods::ApplyScriptCarTweaks(1.0f, 1.0f, 1.0f, false);
#ifndef MC3DR_MOD_HOST_TEST
    game::mods::world::ClearAll();
#endif
    if (g_L) {
        lua_close(g_L);
        g_L = nullptr;
    }
}

void FireEventLocked(const char* event_name) {
    if (!g_L || !event_name) return;
    auto it = g_events.find(event_name);
    if (it == g_events.end() || it->second.empty()) return;
    // Copy list so callbacks registering new listeners don't invalidate iterators
    const std::vector<EventEntry> listeners = it->second;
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
            LOGE("[MOD:%s] error in \"%s\" handler: %s",
                 e.mod_folder.c_str(), event_name, err ? err : "unknown error");
            lua_pop(g_L, 1);
        }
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
        if (!m.enabled || !m.has_script) continue;

        const fs::path script_path = fs::path(m.path) / m.entry;
        std::error_code ec;
        if (!fs::is_regular_file(script_path, ec) || ec) continue;
        const uintmax_t sz = fs::file_size(script_path, ec);
        if (ec || sz == 0u || sz > kMaxScriptBytes) {
            LOGW("[WARN] mod_lua: skipping invalid script size in %s/%s", m.folder.c_str(), m.entry.c_str());
            continue;
        }

        std::ifstream in(script_path, std::ios::binary);
        if (!in) continue;
        std::ostringstream ss;
        ss << in.rdbuf();
        const std::string code = ss.str();

        g_contexts.push_back(ModContext{
            m.folder, m.mod_name, m.path, m.version, m.author,
            0u, 1.0f, 1.0f, 1.0f, false
        });
        ModContext* ctx = &g_contexts.back();

        const std::string chunk_name = "@" + m.folder + "/" + m.entry;
        if (luaL_loadbufferx(g_L, code.data(), code.size(), chunk_name.c_str(), "t") != LUA_OK) {
            const char* err = lua_tostring(g_L, -1);
            LOGE("[MOD:%s] syntax error in %s: %s", m.folder.c_str(), m.entry.c_str(), err ? err : "?");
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
            LOGE("[MOD:%s] runtime error in %s: %s", m.folder.c_str(), m.entry.c_str(), err ? err : "?");
            lua_pop(g_L, 1);
            continue;
        }

        m.script_loaded = true;
        m.menu_button_count = static_cast<uint32_t>(ctx->button_count);
        m.has_car_tweaks = ctx->has_car_tweaks;
    }

    // Update has_car_tweaks flags in case init callbacks set them
    FireEventLocked("init");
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
    const ButtonEntry& b = g_buttons[index];
    LOGI("[MOD:%s] button clicked: \"%s\"", b.mod_folder.c_str(), b.label.c_str());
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
        LOGE("[MOD:%s] button \"%s\" error: %s", b.mod_folder.c_str(), b.label.c_str(), err ? err : "?");
        lua_pop(g_L, 1);
    }
}

bool HasListeners(const char* event_name) {
    if (!event_name) return false;
    if (std::strcmp(event_name, "tick") == 0) return g_has_tick.load(std::memory_order_relaxed);
    if (std::strcmp(event_name, "main_menu") == 0) return g_has_main_menu.load(std::memory_order_relaxed);
    if (std::strcmp(event_name, "race_start") == 0) return g_has_race_start.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(g_lua_mu);
    return g_events.count(event_name) > 0u;
}

void FireEvent(const char* event_name) {
    if (!HasListeners(event_name)) return;
    std::lock_guard<std::mutex> lk(g_lua_mu);
    FireEventLocked(event_name);
}

}  // namespace game::mods::lua
