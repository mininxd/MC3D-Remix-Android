#include "game/mod_controls.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <mutex>
#include <string_view>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "common/online_client.h"
#include "common/options.h"
#include "core/input.h"
#include "game/cheats_hook.h"
#include "game/mod_log.h"
#include "game/mod_media.h"
#include "game/touch_context.h"
#include "host.h"

namespace game::mods::controls {
namespace {

constexpr std::string_view kKeys[] = {
    "a", "b", "x", "y", "rb", "lb", "lt", "rt", "up", "down", "left", "right",
    "", "select", "l3", "r3", "left_stick", "right_stick"
};
constexpr int kColumns = kAtlasWidth / kIconSize;
constexpr size_t kRowBytes = kAtlasWidth * 4;
constexpr size_t kIconBytes = kIconSize * kIconSize * 4;

// Profiles are immutable after registration. Lua publishes one at the end of a tick.
std::vector<Profile> profiles;
Profile requested, active;
std::array<Indicator,kMaxActions> pending_icons{}, active_icons{};
bool ticking = false, eligible = false;
std::mutex mu;
std::vector<std::string> icon_owners;
std::vector<uint8_t> atlas;
uint64_t revision = 0;
struct PadHold {
    uint64_t deadline = 0, tap_until = 0;
};
struct State {
    std::array<Value, kMaxActions> touch{}, pad{};
    std::array<bool, kMaxActions> taps{}, pressed{}, released{}, dragged{};
    std::array<float,kMaxActions> travel{};
    std::array<Value, kMaxActions> gestures{};
    std::array<PadHold, kMaxActions> holds{};
    float dx = 0, dy = 0;
} live, snapshot;
uint16_t held = 0, suppressed = 0;

bool Gameplay() {
    const auto& t = Telemetry();
    return static_cast<UiContext>(t.ui_context.load()) == UiContext::Gameplay &&
           !t.in_game_pause && !t.in_city_map && !t.in_save_screen &&
           !t.race_intro && !t.race_countdown && !Opt().online_mode && !g_focus_paused;
}

Value Read(const State& state, size_t i) {
    auto v = state.touch[i].down ? state.touch[i] : state.pad[i];
    v.down |= state.taps[i];
    return v;
}

void SetProfile(const Profile& next) {
    if (active == next) return;
    // Don't turn a held trigger into gas, or a held confirm into a new action.
    if ((active && active->exclusive) || (next && next->exclusive)) suppressed |= held & 0xcfff;
    if (active) suppressed |= held & active->reserved;
    if (next) suppressed |= held & next->reserved;
    live = {};
    active = next;
}

int Icon(lua_State* L) {
    if (ticking || icon_owners.size() >= kColumns * kIconRows) return 0;
    const auto path = media::Asset(L, ".rgba");
    if (path.empty()) return 0;
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (file.tellg() != std::streamoff(kIconBytes)) return 0;
    file.seekg(0);
    std::vector<uint8_t> pixels(kIconBytes);
    if (!file.read(reinterpret_cast<char*>(pixels.data()), pixels.size())) return 0;
    const auto n = icon_owners.size();
    icon_owners.emplace_back(lua_tostring(L, lua_upvalueindex(1)));
    {
        std::lock_guard lock(mu);
        atlas.resize(kIconRows * kIconSize * kRowBytes);
        const auto offset = (n / kColumns * kRowBytes + (n % kColumns) * 4) * kIconSize;
        for (int i = 0; i < kIconSize; ++i)
            std::copy_n(pixels.data() + i * kIconSize * 4, kIconSize * 4,
                        atlas.data() + offset + i * kRowBytes);
        ++revision;
    }
    lua_pushinteger(L, n + 1);
    return 1;
}

int Field(lua_State* L, const char* key) {
    lua_pushstring(L, key);
    return lua_rawget(L, -2);
}

std::string Text(lua_State* L, const char* key) {
    const int type = Field(L, key);
    size_t n = 0;
    const char* str = type == LUA_TSTRING ? lua_tolstring(L, -1, &n) : nullptr;
    std::string out = type == LUA_TNIL ? "" : str && n && n <= 24 ? std::string(str, n) : "?";
    lua_pop(L, 1);
    return out;
}

float Number(lua_State* L, const char* key) {
    const int type = Field(L, key);
    float out = type == LUA_TNUMBER ? float(lua_tonumber(L, -1)) : type == LUA_TNIL ? 0.f : -1.f;
    lua_pop(L, 1);
    return out;
}

bool Flag(lua_State* L, const char* key) {
    const bool yes = Field(L, key) == LUA_TBOOLEAN && lua_toboolean(L, -1);
    lua_pop(L, 1);
    return yes;
}

int Define(lua_State* L) {
    if (ticking || profiles.size() >= 32 || lua_gettop(L) != 1 || !lua_istable(L, 1)) return 0;
    auto p = std::make_shared<Layout>();
    p->dir = lua_tostring(L, lua_upvalueindex(1));
    p->owner = lua_tostring(L, lua_upvalueindex(2));
    p->exclusive = Flag(L, "exclusive");
    p->revision = revision;
    if (Field(L, "actions") != LUA_TTABLE) return 0;
    const auto count = lua_rawlen(L, 2);
    if (!count || count > kMaxActions) return 0;
    for (size_t i = 1; i <= count; ++i) {
        if (lua_rawgeti(L, 2, i) != LUA_TTABLE) return 0;
        Action a;
        a.id = Text(L, "id");
        if (a.id.empty() || a.id == "dx" || a.id == "dy" ||
            a.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos ||
            std::any_of(p->actions.begin(), p->actions.end(), [&](auto& other) { return a.id == other.id; })) return 0;
        const auto key = Text(L, "pad");
        if (!key.empty()) {
            const auto it = std::find(std::begin(kKeys), std::end(kKeys), key);
            if (it == std::end(kKeys)) return 0;
            a.pad = int(it - kKeys);
            a.stick = a.pad >= 16;
        }
        const bool consume = Flag(L, "consume");
        const auto native = Text(L, "native");
        a.camera = native == "camera";
        a.city_map = native == "city_map";
        if (!native.empty() && ((!a.camera && !a.city_map) || consume || (p->exclusive && a.camera))) return 0;
        const float ms = Number(L, "hold_ms");
        if (ms != 0) {
            if (consume || a.camera || (p->exclusive && !a.city_map) || !(ms >= 100 && ms <= 5000 && ms == std::floor(ms))) return 0;
            a.hold_ms = uint16_t(ms);
        }
        if (consume || a.hold_ms || !native.empty()) {
            if (a.pad < 0 || a.stick || (p->reserved & (1u << a.pad))) return 0;
            p->reserved |= 1u << a.pad;
        }
        a.x = Number(L, "x");
        a.y = Number(L, "y");
        a.radius = Number(L, "radius");
        a.drag = Flag(L, "drag");
        a.gesture = Flag(L, "gesture");
        a.continuous = Flag(L, "continuous");
        if (a.gesture && (!a.radius || a.stick || a.drag || a.pad >= 0)) return 0;
        if (a.continuous && (a.stick || a.hold_ms || a.gesture)) return 0;
        const auto anchor = Text(L, "anchor");
        if (anchor == "left") a.anchor = -1;
        else if (anchor == "right") a.anchor = 1;
        else if (!anchor.empty()) return 0;
        if (!(a.x >= 0 && a.x <= 1 && a.y >= 0 && a.y <= 1) ||
            !(a.radius == 0 || (a.radius >= .035f && a.radius <= .3f)) ||
            (!a.radius && a.pad < 0) || (a.stick && a.drag) || (!native.empty() && a.radius)) return 0;
        for (auto field : {"icon", "nub"}) {
            const float id = Number(L, field);
            if (id == 0) continue;
            if (!(id >= 1 && id <= icon_owners.size() && id == std::floor(id)) ||
                icon_owners[size_t(id)-1] != p->dir) return 0;
            if (field[0] == 'i') a.icon = int(id)-1;
            else a.nub = int(id)-1;
        }
        p->actions.push_back(std::move(a));
        lua_pop(L, 1);
    }
    profiles.push_back(std::move(p));
    lua_pushinteger(L, profiles.size());
    return 1;
}

int Indicate(lua_State* L) {
    if (!ticking || !requested || requested->owner != lua_tostring(L,lua_upvalueindex(2))) return 0;
    const std::string_view name = luaL_checkstring(L,1);
    const auto icon = luaL_checkinteger(L,2), arrow = luaL_optinteger(L,3,0);
    const float angle = luaL_optnumber(L,4,0);
    auto owned = [](lua_Integer id) {
        return id > 0 && size_t(id) <= icon_owners.size() && icon_owners[id-1] == requested->dir;
    };
    if (!owned(icon) || (arrow && !owned(arrow)) || !std::isfinite(angle)) return 0;
    for (size_t i=0; i<requested->actions.size(); ++i) {
        const auto& a = requested->actions[i];
        if (a.id != name || !a.radius || a.stick) continue;
        auto& indicator = pending_icons[i];
        indicator.icon = int(icon)-1;
        indicator.arrow = int(arrow)-1;
        indicator.angle = angle;
        lua_pushboolean(L,true);
        return 1;
    }
    return 0;
}

// Read the original pointer even after it leaves its button. Hiding a stick
// only changes touch routing, so the controller can still aim with that stick.
int Capture(lua_State* L) {
    if (!ticking || !requested || requested->owner != lua_tostring(L,lua_upvalueindex(2))) return 0;
    const std::string_view name = luaL_checkstring(L,1);
    for (size_t i=0; i<requested->actions.size(); ++i) {
        const auto& a = requested->actions[i];
        if (a.id != name || !a.radius) continue;
        pending_icons[i].hidden = lua_toboolean(L,2);
        pending_icons[i].latched = lua_toboolean(L,3);
        const bool current = requested == active;
        lua_createtable(L,0,7);
        auto flag = [&](const char* key, bool value) {
            lua_pushboolean(L,current && value);
            lua_setfield(L,-2,key);
        };
        flag("down",snapshot.touch[i].down);
        flag("pressed",snapshot.pressed[i]);
        flag("released",snapshot.released[i]);
        flag("dragged",snapshot.dragged[i]);
        flag("pad",snapshot.pad[i].down);
        lua_pushnumber(L,current ? snapshot.gestures[i].x : 0); lua_setfield(L,-2,"dx");
        lua_pushnumber(L,current ? snapshot.gestures[i].y : 0); lua_setfield(L,-2,"dy");
        return 1;
    }
    return 0;
}

int Use(lua_State* L) {
    if (!ticking || !eligible) return 0;
    const char* owner = lua_tostring(L, lua_upvalueindex(2));
    if (requested && requested->owner != owner) return 0;
    if (lua_isnoneornil(L, 1)) {
        requested.reset();
        return 0;
    }
    const auto n = lua_tointeger(L, 1);
    if (n < 1 || size_t(n) > profiles.size() || profiles[n-1]->owner != owner) return 0;
    if (requested != profiles[n-1]) pending_icons = {};
    requested = profiles[n-1];
    const bool current = requested == active;
    lua_createtable(L, 0, int(requested->actions.size()) + 2);
    for (size_t i = 0; i < requested->actions.size(); ++i) {
        const auto& a = requested->actions[i];
        const auto v = current ? Read(snapshot, i) : Value{};
        if (a.gesture) {
            const auto delta = current ? snapshot.gestures[i] : Value{};
            lua_createtable(L, 0, 4);
            lua_pushboolean(L, current && snapshot.touch[i].down); lua_setfield(L, -2, "down");
            lua_pushboolean(L, current && snapshot.taps[i]); lua_setfield(L, -2, "pressed");
            lua_pushnumber(L, delta.x); lua_setfield(L, -2, "dx");
            lua_pushnumber(L, delta.y); lua_setfield(L, -2, "dy");
        } else if (a.continuous) {
            lua_pushboolean(L, current && (snapshot.touch[i].down || snapshot.pad[i].down));
        } else if (a.stick) {
            lua_createtable(L, 0, 2);
            lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
        } else lua_pushboolean(L, v.down);
        lua_setfield(L, -2, a.id.c_str());
    }
    lua_pushnumber(L, current ? snapshot.dx : 0); lua_setfield(L, -2, "dx");
    lua_pushnumber(L, current ? snapshot.dy : 0); lua_setfield(L, -2, "dy");
    return 1;
}

}  // namespace

void Register(lua_State* L, const std::string& folder, const std::string& dir) {
    static const luaL_Reg functions[] = {
        {"icon", Icon}, {"define", Define}, {"use", Use}, {"indicate",Indicate}, {"capture",Capture}, {nullptr, nullptr}
    };
    lua_newtable(L);
    lua_pushlstring(L, dir.data(), dir.size());
    lua_pushlstring(L, folder.data(), folder.size());
    luaL_setfuncs(L, functions, 2);
    lua_setfield(L, -2, "controls");
}

void BeginTick() {
    ticking = true;
    requested.reset();
    eligible = !profiles.empty() && Gameplay() && !cheats::IsNativeReplayPlaybackActive() &&
               !cheats::IsOnlineCruiseActive() && !online::IsInOnlineRaceSession();
    std::lock_guard lock(mu);
    snapshot = live;
    live.dx = live.dy = 0;
    live.taps = {};
    live.pressed = live.released = {};
    live.gestures = {};
}

void EndTick() {
    ticking = false;
    if (requested != active && Opt().verbose_logs) {
        const auto& p = requested ? requested : active;
        WriteModLog(p->dir, logx::Level::Info, requested ?
            std::string("controls: ") + (p->exclusive ? "exclusive" : "overlay") +
            ", actions=" + std::to_string(p->actions.size()) : "controls: restored game input");
    }
    std::lock_guard lock(mu);
    SetProfile(requested);
    active_icons = pending_icons;
    for (size_t i=0; i<active_icons.size(); ++i) {
        if (active_icons[i].hidden) {
            live.touch[i] = {};
            live.taps[i] = live.pressed[i] = live.released[i] = false;
        }
    }
}

void Cancel(const std::string& folder) {
    if (requested && requested->owner == folder) requested.reset();
}

void Clear() {
    std::lock_guard lock(mu);
    SetProfile({});
    requested.reset();
    profiles.clear();
    icon_owners.clear();
    atlas.clear();
    ticking = false;
}

Profile Active() {
    if (!Gameplay()) return {};
    std::lock_guard lock(mu);
    return active;
}

void ResetInput() {
    std::lock_guard lock(mu);
    live = {};
    if (active && active->exclusive) suppressed |= held & 0xcfff;
    if (active) suppressed |= held & active->reserved;
}

bool CapturePad(input::Pad& p, bool gameplay, uint64_t now_ms) {
    std::lock_guard lock(mu);
    const bool enabled = gameplay && Gameplay();
    const uint16_t previous = held;
    held = (p.buttons & 0xefu) << 8;
    for (int i = 0; i < 8; ++i) {
        const uint8_t threshold = (i == 6 || i == 7) ? 0x30u : 0x40u;
        if (p.analog[i] > threshold) held |= 1u << i;
    }
    suppressed &= held;
    p.buttons &= ~(suppressed >> 8);
    for (int i = 0; i < 8; ++i) if (suppressed & (1u << i)) p.analog[i] = 0;
    if (!active) return false;
    if (!enabled) {
        live = {};
        if (active->exclusive) suppressed |= held & 0xcfff;
        suppressed |= held & active->reserved;
        return false;
    }
    uint16_t native_taps = 0;
    bool camera = false, city_map = false;
    for (size_t i = 0; i < active->actions.size(); ++i) {
        const auto& action = active->actions[i];
        const int key = action.pad;
        if (key < 0) continue;
        auto& v = live.pad[i];
        if (action.hold_ms) {
            auto& h = live.holds[i];
            const uint16_t bit = 1u << key;
            if (!p.connected || (suppressed & bit)) {
                h = {};
                v = {};
                continue;
            }
            const bool down = held & bit;
            if (down && !h.deadline) h = {now_ms + action.hold_ms, 0};
            if (h.deadline && !v.down && now_ms >= h.deadline) {
                live.taps[i] = true;
                if (action.city_map) h.tap_until = now_ms + 150;
            }
            if (!down && h.deadline) {
                // A connection check can poll first. Keep a short press visible to XInputGetState.
                if (!action.city_map && now_ms < h.deadline) h.tap_until = now_ms + 80;
                h.deadline = 0;
            }
            v.down = down && now_ms >= h.deadline;
            if (now_ms < h.tap_until) {
                if (action.city_map) city_map = true;
                else native_taps |= bit;
            }
        } else if (key < 16) {
            v.down = p.connected && (((held & ~suppressed) >> key) & 1);
            if (v.down && !(previous & (1u << key))) live.taps[i] = true;
            camera |= action.camera && v.down;
            city_map |= action.city_map && v.down;
        } else {
            float x = (key == 16 ? p.lx : p.rx) / 32767.f;
            float y = (key == 16 ? p.ly : p.ry) / 32767.f;
            float m = std::hypot(x, y);
            // Match the driving camera's radial threshold on the right stick.
            const float deadzone = key == 16 ? .08f : .14f;
            float k = m > deadzone ? std::min(1.f, (m - deadzone) / (1.f - deadzone)) / m : 0;
            v = {k > 0, x * k, y * k};
        }
    }
    if (!active->exclusive) {
        p.buttons = (p.buttons & ~(active->reserved >> 8)) | (native_taps >> 8);
        for (int i = 0; i < 8; ++i) {
            if (active->reserved & (1u << i)) p.analog[i] = native_taps & (1u << i) ? 255 : 0;
        }
        if (camera) touch::PressCamera(p);
        if (city_map) p.buttons |= 0x20u;
        return false;
    }
    p.buttons &= 0x30u & ~(active->reserved >> 8);
    if (city_map) p.buttons |= 0x20u;
    std::fill(std::begin(p.analog), std::end(p.analog), 0);
    p.lx = p.ly = p.rx = p.ry = 0;
    return true;
}

Circle Action::Bounds(float w, float h) const {
    const float r = std::min(std::min(w,h) * .5f, std::max(22.f, radius * h));
    const float cx = anchor == 0 ? x * w : anchor < 0 ? x * h : w - x * h;
    return {std::clamp(cx, r, w-r), std::clamp(y*h, r, h-r), r};
}

int Hit(const Layout& layout, float x, float y, float w, float h) {
    std::lock_guard lock(mu);
    int best = -1;
    float limit = 1.07f;
    for (size_t i = 0; i < layout.actions.size(); ++i) {
        const auto& a = layout.actions[i];
        if (!a.radius || (&layout == active.get() && active_icons[i].hidden)) continue;
        auto b = a.Bounds(w, h);
        const float distance = std::hypot(x-b.x, y-b.y) / b.r;
        if (distance < limit) { limit = distance; best = int(i); }
    }
    return best;
}

void Touch(const Profile& p, size_t i, bool down, float x, float y) {
    std::lock_guard lock(mu);
    if (!p || p != active || i >= p->actions.size()) return;
    auto& v = live.touch[i];
    if (active_icons[i].hidden) return;
    if (down && !v.down) {
        live.taps[i] = live.pressed[i] = true;
        live.travel[i] = 0;
        live.dragged[i] = false;
    }
    if (!down && v.down) live.released[i] = true;
    const float m = std::max(1.f, std::hypot(x,y));
    v = down ? Value{true, x/m, y/m} : Value{};
}

void Drag(const Profile& p, float dx, float dy, int action) {
    std::lock_guard lock(mu);
    if (!p || p != active) return;
    if (action >= 0) {
        if (size_t(action) >= p->actions.size() || !live.touch[action].down) return;
        auto& delta = live.gestures[action];
        delta.x += dx;
        delta.y += dy;
        live.travel[action] += std::hypot(dx,dy);
        if (live.travel[action] >= .012f) live.dragged[action] = true;
        if (p->actions[action].gesture) return;
        if (!p->actions[action].drag) return;
    }
    live.dx += dx;
    live.dy += dy;
}

Indicator GetIndicator(const Profile& p, size_t i) {
    std::lock_guard lock(mu);
    return p && p == active && i < p->actions.size() ? active_icons[i] : Indicator{};
}

Value Feedback(const Profile& p, size_t i) {
    std::lock_guard lock(mu);
    return p && p == active && i < p->actions.size() ? Read(live, i) : Value{};
}

uint64_t CopyIcons(uint64_t uploaded, std::vector<uint8_t>& pixels) {
    std::lock_guard lock(mu);
    if (atlas.empty() || revision == uploaded) return uploaded;
    pixels = atlas;
    return revision;
}

}  // namespace game::mods::controls
