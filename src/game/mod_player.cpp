#include "game/mod_player.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "common/online_client.h"
#include "common/options.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_log.h"
#include "game/mod_lua_bindings.h"
#include "game/mod_scale.h"
#include "game/mod_vehicle.h"
#include "game/touch_context.h"

namespace game::mods::player {
namespace {

using lua::tl_guest_base;
using lua::tl_guest_ctx;
using safe_mem::Read32;
using safe_mem::ReadF32;
using safe_mem::CanAccess;

struct Vec {
    float x, y, z;
    Vec operator+(Vec v) const { return {x+v.x, y+v.y, z+v.z}; }
    Vec operator-(Vec v) const { return {x-v.x, y-v.y, z-v.z}; }
    Vec operator*(float f) const { return {x*f, y*f, z*f}; }
    float Dot(Vec v) const { return x*v.x + y*v.y + z*v.z; }
    float Length() const { return std::sqrt(Dot(*this)); }
};

Vec Position(const Matrix34& m) { return {m[9], m[10], m[11]}; }
Vec Right(float yaw) { return {std::cos(yaw), 0, std::sin(yaw)}; }
Vec Forward(float yaw, float pitch) {
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
}

bool InsideVehicle(Vec pos, const Matrix34& frame) {
    const Vec d = pos - Position(frame);
    return std::abs(d.y) < 1.6f &&
           std::abs(d.x * frame[0] + d.z * frame[2]) < 1.12f &&
           std::abs(d.x * frame[6] + d.z * frame[8]) < 2.35f;
}

struct Traffic {
    uint32_t address, type;
    Matrix34 matrix;
    float speed;
};
struct Stop { uint32_t address = 0, type = 0; float seconds = 0; };
struct Session {
    std::string owner;
    uint32_t car = 0, event = 0, instance = 0, ambient = 0, model = 0;
    bool foot = true, parked_car = false;
    bool wheel_ground = false;
    bool crouch = false, look_back = false;
    float lift = 0, vertical_speed = 0, log_delay = 0;
    unsigned camera_log = 0;
    Vec feet{};
    float yaw = 0, pitch = -.12f, distance = 3.5f, clearance = .35f;
    Matrix34 car_frame{};
    std::array<Stop, 8> stops{};
};

// Only the Lua thread mutates a session. Hooks observe published IDs and matrices.
Session session;
std::atomic<uint32_t> hidden{}, occupied{}, local_inst{}, collider_inst{};
std::array<std::atomic<uint32_t>, 8> stopped{};
std::atomic<bool> foot{};
std::mutex input_mu, camera_mu;
Input latest, controls;
Matrix34 camera;
uint32_t camera_va = 0;
std::atomic<unsigned> camera_passes{};
bool ticking = false, claimed = false, paused = false, moved = false, transitioned = false;
bool started = false, tried_start = false, tried_traffic = false, tried_exit = false;
float dt, turn, tilt;
int casts;
std::vector<Traffic> traffic;
uint32_t last_hit = 0;
std::string last_status, last_owner;

bool Status(lua_State* L, const char* reason, bool ready = false) {
    if (!Opt().verbose_logs) return ready;
    const char* owner = lua_tostring(L, lua_upvalueindex(1));
    if (last_status == reason && last_owner == owner) return ready;
    last_status = reason;
    last_owner = owner;
    const auto city = Read32(0x00533e24), event = city ? Read32(city + 4) : 0;
    const auto app = Read32(0x00557ed0);
    char line[320];
    std::snprintf(line, sizeof(line),
        "player.cruise: %s (ui=%u app=%u mode=%u event=%u traffic=%zu x=%.2f y=%.2f z=%.2f)",
        reason, unsigned(Telemetry().ui_context.load()), app ? Read32(app + 4) : 0,
        Read32(0x0053f2d4), event ? Read32(event + 0x10) : 0, traffic.size(),
        session.feet.x, session.feet.y, session.feet.z);
    WriteModLog(lua_tostring(L, lua_upvalueindex(2)), logx::Level::Info, line);
    return ready;
}

void Release() {
    session = {};
    foot = false;
    camera_passes = 0;
    hidden = occupied = local_inst = collider_inst = 0;
    for (auto& id : stopped) id = 0;
    claimed = false;
    traffic.clear();
}

bool ValidFrame(uint32_t address, Matrix34& out) {
    if (!CanAccess(address, sizeof(out))) return false;
    std::memcpy(out.data(), kernel::HostPtr(address), sizeof(out));
    for (float v : out) if (!(std::abs(v) < 100000)) return false;
    for (int i = 0; i < 9; i += 3) {
        Vec axis{out[i], out[i+1], out[i+2]};
        if (std::abs(axis.Dot(axis) - 1) > .09f) return false;
    }
    return true;
}

bool Ground(Vec& p, float above, float below, uint32_t exclude) {
    float y = 0;
    if (!cheats::ProbeWorldGroundY(*tl_guest_ctx, tl_guest_base, p.x, p.z, p.y + above, p.y - below, y, exclude) ||
        !std::isfinite(y) || y > p.y + above || y < p.y - below) return false;
    p.y = y;
    return true;
}

bool Ray(Vec from, Vec to, Vec& hit, Vec* normal = nullptr) {
    float point[3]{}, n[3]{};
    if (!cheats::CastModWorldRay(*tl_guest_ctx, tl_guest_base, from.x, from.y, from.z,
                                 to.x, to.y, to.z, point, collider_inst.load(), normal ? n : nullptr)) return false;
    hit = {point[0], point[1], point[2]};
    if (normal) *normal = {n[0], n[1], n[2]};
    return true;
}

Vec Feet() { return session.feet + Vec{0, session.lift, 0}; }
float EyeHeight() { return session.crouch ? .94f : 1.4f; }

void ScanTraffic() {
    traffic.clear();
    const auto root = Read32(0x0050152c);
    const auto mgr = root ? Read32(root + 8) : 0;
    if (!CanAccess(mgr, 0x134)) return;
    const auto count = safe_mem::Read16(mgr + 0x12c);
    const auto pool = Read32(mgr + 0x130);
    const auto level = Read32(0x005580f0);
    const auto states = level ? Read32(level + 0x20) : 0;
    if (!count || count > 128 || !states || !CanAccess(pool, count * 0x21c)) return;
    for (uint32_t i = 0; i < count; ++i) {
        const auto a = pool + i * 0x21c;
        const auto idx = safe_mem::Read16(a + 0x2c, 0xffff);
        if (idx == 0xffff || safe_mem::Read8(states + idx, 255) > 2 || !Read32(a + 0xfc)) continue;
        const auto model = Read32(a + 0x138);
        if (!CanAccess(model, 0x298) || Read32(model + 0x294) == 6 || Read32(a + 0xec)) continue;
        Traffic t{a, model, {}, ReadF32(a + 0xe0)};
        if (!ValidFrame(a + 0x34, t.matrix) || !(std::abs(t.speed) < 300)) continue;
        traffic.push_back(t);
    }
}

Traffic* Find(uint32_t address, uint32_t type) {
    for (auto& t : traffic) if (t.address == address && t.type == type) return &t;
    return nullptr;
}

bool Available(lua_State* L) {
    return ticking && claimed && session.owner == lua_tostring(L, lua_upvalueindex(1));
}

bool Start(lua_State* L) {
    if (!ticking || !tl_guest_ctx || !tl_guest_base) return false;
    if (paused) return Status(L, "paused or map open");
    const char* name = lua_tostring(L, lua_upvalueindex(1));
    if (!session.owner.empty() && session.owner != name) return false;
    if (claimed) return true;
    if (tried_start) return false;
    tried_start = true;
    const auto& tel = Telemetry();
    if (static_cast<UiContext>(tel.ui_context.load()) != UiContext::Gameplay || tel.in_save_screen)
        return Status(L, "waiting for gameplay");
    if (tel.race_intro || tel.race_countdown) return Status(L, "race staging");
    if (cheats::IsNativeReplayPlaybackActive()) return Status(L, "replay");
    if (Opt().online_mode || cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession())
        return Status(L, "online");
    const auto city = Read32(0x00533e24);
    const auto event = city ? Read32(city + 4) : 0;
    if (Read32(0x0053f2d4) != 2 || !event || Read32(event + 0x10) != 1)
        return Status(L, "waiting for Career Cruise");
    const auto mgr = Read32(0x00558814);
    const auto p = mgr ? Read32(mgr + 8) : 0;
    const auto car = p ? Read32(p + 0x14) : 0;
    if (!CanAccess(car, 0x20)) return Status(L, "waiting for local vehicle");
    const auto inst = Read32(car + 0x1c), sim = Read32(car + 8);
    if (!CanAccess(inst, 0x40) || !CanAccess(sim, 0x184) || Read32(sim + 4) != car)
        return Status(L, "waiting for vehicle instance and simulation");
    const auto collider = Read32(sim + 0x68);
    if (!CanAccess(collider, 0x78) || !CanAccess(Read32(collider + 0x10), 0x8c))
        return Status(L, "waiting for collider");
    Matrix34 frame;
    if (!ValidFrame(inst + 0x10, frame)) return Status(L, "invalid vehicle transform");
    if (event != session.event || car != session.car || inst != session.instance) {
        Release();
        auto spawn = Position(frame);
        if (!Ground(spawn, 1.2f, 3.0f, Read32(collider + 4))) {
            // At a road seam the wheels can be supported while the center probe misses.
            bool airborne;
            if (frame[4] < .72f || !vehicle::ReadAirborne(sim, airborne) || airborne) {
                session.feet = spawn;
                return Status(L, "no walkable ground at vehicle; retrying");
            }
            spawn.y -= cheats::ReadVehInstRestClearance(sim, collider);
            session.wheel_ground = true;
        }
        session.owner = name;
        session.event = event;
        session.car = car;
        session.instance = inst;
        session.feet = spawn;
        session.clearance = std::clamp(frame[10] - spawn.y, .15f, 1.3f);
        session.yaw = std::atan2(-frame[6], frame[8]);
        started = true;
    }
    if (!session.parked_car) session.car_frame = frame;
    if (!session.foot) session.yaw = std::atan2(-frame[6], frame[8]);
    local_inst = inst;
    collider_inst = Read32(collider + 4);
    ScanTraffic();
    if (session.ambient && !Find(session.ambient, session.model)) session.ambient = 0;
    for (auto& s : session.stops) {
        s.seconds -= dt;
        if (s.seconds <= 0 || !Find(s.address, s.type)) s = {};
    }
    if (session.foot) {
        const auto passes = camera_passes.load();
        if (Opt().verbose_logs && passes != session.camera_log) {
            session.camera_log = passes;
            char line[144];
            std::snprintf(line, sizeof(line), "player.camera: city=%u view=%u feet=(%.2f,%.2f,%.2f)",
                passes & 1u, (passes >> 1) & 1u, session.feet.x, session.feet.y, session.feet.z);
            WriteModLog(lua_tostring(L, lua_upvalueindex(2)), logx::Level::Info, line);
        }
        float dx = 0, dy = 0;
        ConsumeRaceTouchOrbit(dx, dy);
        turn = -dx + tel.race_orbit_rs_x.load() * dt * 2.8f;
        tilt = -dy + tel.race_orbit_rs_y.load() * dt * 1.5f;
    }
    claimed = true;
    return Status(L, !session.foot ? "driving" : session.wheel_ground ?
                  "on foot (wheel contact, center probe missed)" : "on foot", true);
}

void Number(lua_State* L, const char* name, float value) {
    lua_pushnumber(L, value);
    lua_setfield(L, -2, name);
}
void Flag(lua_State* L, const char* name, bool value) {
    lua_pushboolean(L, value);
    lua_setfield(L, -2, name);
}
void Coordinates(lua_State* L, Vec p) {
    Number(L, "x", p.x);
    Number(L, "y", p.y);
    Number(L, "z", p.z);
}

int State(lua_State* L) {
    if (!Start(L)) return 0;
    lua_createtable(L, 0, 22);
    Coordinates(L, session.foot ? Feet() : Position(session.car_frame));
    Number(L, "yaw", session.yaw);
    Number(L, "pitch", session.pitch);
    Number(L, "dt", dt);
    Number(L, "steer", controls.steer);
    Number(L, "forward", controls.forward);
    Number(L, "turn", turn);
    Number(L, "tilt", tilt);
    Number(L, "speed", Telemetry().speed_kmh.load());
    Flag(L, "started", started);
    Flag(L, "on_foot", session.foot);
    Flag(L, "gas", controls.gas);
    Flag(L, "brake", controls.brake);
    Flag(L, "handbrake", controls.handbrake);
    Flag(L, "look_back", controls.look_back);
    Flag(L, "camera", controls.camera);
    Flag(L, "flash", controls.flash);
    float nearby = 10000, impact = 0;
    for (const auto& t : traffic) {
        const auto pos = session.foot ? session.feet : Position(session.car_frame);
        if (!session.foot && t.address == session.ambient) continue;
        const auto delta = pos - Position(t.matrix);
        if (std::abs(delta.y) > 1.6f) continue;
        nearby = std::min(nearby, delta.Length());
        if (session.foot && InsideVehicle(pos, t.matrix)) {
            impact = std::max(impact, std::abs(t.speed));
        }
    }
    Number(L, "nearest", nearby);
    Number(L, "contact_speed", session.foot ? impact : 0);
    return 1;
}

bool CanWalkTo(Vec from, Vec to, Vec& normal) {
    auto blocks = [&](const Matrix34& m) {
        if (!InsideVehicle(to, m) || InsideVehicle(from, m)) return false;
        const Vec side{m[0], 0, m[2]}, end{m[6], 0, m[8]};
        normal = std::abs((from - Position(m)).Dot(side)) >= 1.12f ? side : end;
        return true;
    };
    if (session.parked_car && blocks(session.car_frame)) return false;
    for (const auto& t : traffic) {
        if (std::abs(t.speed) <= 1.8f && blocks(t.matrix)) return false;
    }
    return true;
}

bool WalkableGround(Vec& to, Vec delta) {
    const auto exclude = collider_inst.load();
    if (Ground(to, .52f, 1.05f, exclude)) return true;
    // Bridge a missing triangle edge only if both sides have compatible support.
    const float radius = .16f / delta.Length();
    for (Vec offset : {delta * radius, Vec{-delta.z, 0, delta.x} * radius}) {
        Vec a = to + offset, b = to - offset;
        if (Ground(a, .52f, 1.05f, exclude) && Ground(b, .52f, 1.05f, exclude) &&
            std::abs(a.y - b.y) <= .38f) {
            to.y = (a.y + b.y) * .5f;
            return true;
        }
    }
    return false;
}

const char* WalkStep(Vec delta, Vec& normal) {
    const Vec from = session.feet;
    Vec to = from + delta, hit;
    if (!CanWalkTo(from, to, normal)) return "vehicle";
    const Vec chest = Feet() + Vec{0, session.crouch ? .68f : .85f, 0};
    if (Ray(chest, chest + delta * (1 + .22f / delta.Length()), hit, &normal)) return "wall";
    if (!WalkableGround(to, delta)) return "ground";
    if (session.lift > 0) {
        session.lift = std::max(0.f, Feet().y - to.y);
        if (session.lift == 0) session.vertical_speed = 0;
    }
    session.feet = to;
    session.wheel_ground = false;
    return nullptr;
}

void UpdateJump(bool jump) {
    auto& s = session;
    if (jump && s.lift == 0 && !s.crouch) s.vertical_speed = 4.8f;
    if (s.vertical_speed == 0 && s.lift == 0) return;
    const float dy = (s.vertical_speed - 6.f * dt) * dt;
    s.vertical_speed -= 12.f * dt;
    Vec hit;
    const Vec head = Feet() + Vec{0, 1.72f, 0};
    if (dy > 0 && Ray(head, head + Vec{0, dy + .06f, 0}, hit)) s.vertical_speed = 0;
    else s.lift = std::max(0.f, s.lift + dy);
    if (s.lift == 0) s.vertical_speed = 0;
}

int Move(lua_State* L) {
    const float speed = luaL_checknumber(L, 1);
    const float yaw = luaL_checknumber(L, 2), pitch = luaL_checknumber(L, 3);
    const float distance = luaL_optnumber(L, 4, 3.5);
    const float strafe = luaL_optnumber(L, 5, 0);
    if (!Available(L) || moved || !session.foot || !std::isfinite(yaw) ||
        !(std::hypot(speed, strafe) <= 12 && std::abs(pitch) <= 1.4f && distance >= 1 && distance <= 12)) return 0;
    moved = true;
    session.yaw = yaw;
    session.pitch = pitch;
    session.distance = distance;
    auto option = [L](const char* name) {
        if (!lua_istable(L, 6)) return false;
        lua_pushstring(L, name);
        lua_rawget(L, 6);
        const bool value = lua_toboolean(L, -1);
        lua_pop(L, 1);
        return value;
    };
    session.crouch = option("crouch") && session.lift == 0;
    session.look_back = option("look_back");
    UpdateJump(option("jump"));
    const auto step = (Forward(yaw, 0) * speed + Right(yaw) * strafe) * dt;
    const auto before = session.feet;
    const float length = step.Length();
    session.log_delay -= dt;
    if (length > .0001f) {
        const int count = int(std::ceil(length / .22f));
        const Vec delta = step * (1.f / count);
        const char* blocked = nullptr;
        for (int i = 0; i < count; ++i) {
            Vec normal{};
            const char* reason = WalkStep(delta, normal);
            if (!reason) continue;
            blocked = reason;
            normal.y = 0;
            const float n2 = normal.Dot(normal);
            if (n2 < .01f) break;
            const auto tangent = delta - normal * (delta.Dot(normal) / n2);
            if (tangent.Length() < .0001f || WalkStep(tangent, normal)) break;
        }
        if (Opt().verbose_logs && session.log_delay <= 0) {
            session.log_delay = 2;
            char line[220];
            std::snprintf(line, sizeof(line),
                "player.move: %s requested=(%.3f,%.3f) moved=%.3f feet=(%.2f,%.2f,%.2f) camera=%u",
                blocked ? blocked : "clear", step.x, step.z, (session.feet - before).Length(),
                session.feet.x, session.feet.y, session.feet.z, camera_passes.load());
            WriteModLog(lua_tostring(L, lua_upvalueindex(2)), logx::Level::Info, line);
        }
    }
    lua_createtable(L, 0, 5);
    Coordinates(L, Feet());
    Number(L, "distance", (session.feet - before).Length());
    Flag(L, "airborne", session.lift > 0);
    return 1;
}

int Enter(lua_State* L) {
    if (!Available(L) || !session.foot || session.lift > 0 || transitioned) return 0;
    const bool personal = lua_toboolean(L, 1);
    if (!personal && tried_traffic) return 0;
    tried_traffic = true;
    float best = 3.7f;
    Traffic* nearest = nullptr;
    const auto origin = session.feet + Vec{0,1,0};
    Vec hit;
    for (auto& t : traffic) {
        if (personal) break;
        auto pos = Position(t.matrix);
        float d = (pos - origin).Length();
        if (d >= best || std::abs(pos.y - origin.y) > 1.8f || Read32(t.address + 0x13c)) continue;
        if (Ray(origin, pos + Vec{0,.5f,0}, hit)) continue;
        best = d;
        nearest = &t;
    }
    const bool parked = session.parked_car && (Position(session.car_frame) - origin).Length() < best &&
                        !Ray(origin, Position(session.car_frame) + Vec{0,.5f,0}, hit);
    if (!nearest && !parked && !personal) return 0;
    const char* kind = "personal";
    if (nearest && !parked && !personal) {
        kind = session.ambient == nearest->address ? "parked" : "traffic";
        session.ambient = nearest->address;
        session.model = nearest->type;
        session.car_frame = nearest->matrix;
        for (auto& s : session.stops) if (s.address == nearest->address) s = {};
    } else {
        session.ambient = 0;
        if (!parked) {
            auto p = session.feet;
            session.car_frame = Scale3{}.World(-session.yaw, p.x, p.y + session.clearance, p.z);
        }
    }
    session.foot = false;
    session.crouch = session.look_back = false;
    session.camera_log = 0;
    camera_passes = 0;
    session.parked_car = false;
    transitioned = true;
    cheats::PlaceModVehicle(*tl_guest_ctx, tl_guest_base, session.car, session.instance, session.car_frame.data(), true);
    lua_pushstring(L, kind);
    return 1;
}

int Exit(lua_State* L) {
    if (!Available(L) || session.foot || transitioned || tried_exit) return 0;
    tried_exit = true;
    const auto& m = session.car_frame;
    const auto center = Position(m);
    const auto yaw = std::atan2(-m[6], m[8]);
    for (const auto offset : {Right(yaw) * -1.65f, Right(yaw) * 1.65f, Forward(yaw, 0) * -2.9f}) {
        auto dest = center + offset;
        Vec hit;
        const auto origin = center + Vec{0,.7f,0};
        if (Ray(origin, origin + offset, hit) || !Ground(dest, .8f, 2.5f, collider_inst.load())) continue;
        if (std::any_of(traffic.begin(), traffic.end(), [&](const Traffic& t) {
                return t.address != session.ambient && InsideVehicle(dest, t.matrix);
            })) continue;
        session.feet = dest;
        session.yaw = yaw;
        session.pitch = -.12f;
        session.foot = true;
        session.wheel_ground = false;
        session.parked_car = !session.ambient;
        transitioned = true;
        if (auto* t = Find(session.ambient, session.model)) {
            t->matrix = m;
            t->speed = 0;
            cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, t->address, m.data(), 0, dt);
        }
        lua_pushboolean(L, true);
        return 1;
    }
    return 0;
}

// Intersect a ray with a traffic car's oriented body, in the car's local axes.
float Intersect(const Traffic& car, Vec from, Vec dir, float limit, float radius) {
    const auto& m = car.matrix;
    const Vec delta = from - Position(m);
    float lo = 0, hi = limit;
    const float half[] = {.98f + radius, .78f + radius, 2.18f + radius};
    for (int i = 0; i < 3; ++i) {
        const Vec axis{m[i*3], m[i*3+1], m[i*3+2]};
        const float v = dir.Dot(axis), d = delta.Dot(axis) - (i == 1 ? .44f : 0);
        if (std::abs(v) < .00001f) {
            if (std::abs(d) > half[i]) return limit;
            continue;
        }
        const float a = (-half[i] - d) / v, b = (half[i] - d) / v;
        lo = std::max(lo, std::min(a,b));
        hi = std::min(hi, std::max(a,b));
        if (hi < lo) return limit;
    }
    return lo;
}

int Trace(lua_State* L) {
    const float yaw = luaL_checknumber(L, 1), pitch = luaL_checknumber(L, 2);
    const float range = luaL_checknumber(L, 3), radius = luaL_optnumber(L, 4, 0);
    if (!Available(L) || !session.foot) return 0;
    last_hit = 0;
    if (casts >= 16 || !std::isfinite(yaw) ||
        !(std::abs(pitch) <= 1.6f && range > 0 && range <= 500 && radius >= 0 && radius <= 3)) return 0;
    ++casts;
    const Vec start = Feet() + Vec{0,EyeHeight(),0} + Right(yaw) * .2f;
    const auto dir = Forward(yaw, pitch);
    Vec hit;
    const bool wall = Ray(start, start + dir * range, hit);
    float distance = wall ? std::min(range, (hit - start).Length()) : range;
    for (const auto& t : traffic) {
        const auto d = Intersect(t, start, dir, distance, radius);
        if (d < distance) {
            distance = d;
            last_hit = t.address;
        }
    }
    lua_createtable(L, 0, 6);
    Coordinates(L, start + dir * distance);
    Number(L, "distance", distance);
    Flag(L, "hit", wall || last_hit);
    Flag(L, "vehicle", last_hit);
    return 1;
}

int StopTraffic(lua_State* L) {
    const float seconds = luaL_checknumber(L, 1);
    if (!Available(L) || !session.foot || !last_hit || !(seconds > 0 && seconds <= 30)) return 0;
    for (const auto& t : traffic) {
        if (t.address != last_hit || t.address == session.ambient || Read32(t.address + 0x13c)) continue;
        Stop* slot = nullptr;
        for (auto& s : session.stops) {
            if (s.address == t.address) { slot = &s; break; }
            if (!s.address) slot = &s;
        }
        if (!slot) return 0;
        *slot = {t.address, t.type, std::max(seconds, slot->seconds)};
        cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, t.address, t.matrix.data(), 0, dt);
        last_hit = 0;
        lua_pushboolean(L, true);
        return 1;
    }
    return 0;
}

void UpdateCamera() {
    const float yaw = session.yaw + (session.look_back ? 3.14159265f : 0.f), pitch = session.pitch;
    auto right = Right(yaw), back = Forward(yaw, pitch) * -1;
    const Vec up{-std::sin(yaw)*std::sin(pitch), std::cos(pitch), std::cos(yaw)*std::sin(pitch)};
    auto pivot = Feet() + Vec{0,EyeHeight(),0} + right * .34f;
    auto pos = pivot + back * session.distance;
    Vec hit;
    if (Ray(pivot, pos, hit)) pos = pivot + back * std::max(.12f, (hit - pivot).Length() - .15f);
    std::lock_guard lock(camera_mu);
    camera = {right.x,right.y,right.z, up.x,up.y,up.z, back.x,back.y,back.z, pos.x,pos.y,pos.z};
    if (!camera_va) camera_va = mem::AllocSystem(sizeof(camera));
    if (camera_va) std::memcpy(kernel::HostPtr(camera_va), camera.data(), sizeof(camera));
}

}  // namespace

void Register(lua_State* L, const std::string& folder, const std::string& dir) {
    static const luaL_Reg bindings[] = {
        {"cruise",State}, {"move",Move}, {"enter",Enter}, {"exit",Exit},
        {"trace",Trace}, {"stop_traffic",StopTraffic}, {nullptr,nullptr}
    };
    lua_newtable(L);
    lua_pushlstring(L, folder.data(), folder.size());
    lua_pushlstring(L, dir.data(), dir.size());
    luaL_setfuncs(L, bindings, 2);
    lua_setfield(L, -2, "player");
}

void BeginTick() {
    ticking = true;
    claimed = moved = transitioned = false;
    started = tried_start = tried_traffic = tried_exit = false;
    turn = tilt = 0;
    last_hit = casts = 0;
    const auto& tel = Telemetry();
    paused = tel.in_game_pause || tel.in_city_map || g_focus_paused;
    if (session.car && static_cast<UiContext>(tel.ui_context.load()) == UiContext::MainMenu) {
        const uint32_t mgr = Read32(0x00557ed0);
        const uint32_t state = mgr ? Read32(mgr + 4) : 0;
        paused = paused || state == 2 || state == 3;
    }
#ifndef MC3DR_MOD_HOST_TEST
    paused = paused || app::MenuOpen();
#endif
    if (paused && session.car) {
        const uint32_t city = Read32(0x00533e24);
        if (!city || Read32(city + 4) != session.event || Read32(session.event + 0x10) != 1 ||
            Read32(0x0053f2d4) != 2 || Opt().online_mode || cheats::IsOnlineCruiseActive() ||
            online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) Release();
    }
    dt = ReadF32(0x004b2d48);
    if (!(dt > 0 && dt <= .25f)) dt = 1.f / 60;
    dt = std::min(dt, .1f);
    std::lock_guard lock(input_mu);
    controls = latest;
}

void EndTick() {
    ticking = false;
    if (!claimed) {
        if (!paused && session.car) Release();
        return;
    }
    auto& s = session;
    const auto p = s.feet;
    if (s.foot) {
        UpdateCamera();
        if (s.parked_car && (Position(s.car_frame) - p).Length() > 40) s.parked_car = false;
        if (!s.parked_car) s.car_frame = Scale3{}.World(-s.yaw, p.x, p.y + s.clearance, p.z);
        cheats::PlaceModVehicle(*tl_guest_ctx, tl_guest_base, s.car, s.instance, s.car_frame.data(), false);
    }
    if (s.ambient) {
        if (!s.foot) {
            const float speed = Telemetry().speed_kmh.load() / 3.6f;
            cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, s.ambient, s.car_frame.data(),
                                    std::isfinite(speed) ? speed : 0, dt);
        } else if (auto* t = Find(s.ambient, s.model); !t || (Position(t->matrix) - p).Length() > 55) {
            s.ambient = 0;
        }
    }
    for (size_t i = 0; i < stopped.size(); ++i) stopped[i] = s.stops[i].address;
    occupied = s.ambient;
    hidden = (s.foot ? !s.parked_car : s.ambient != 0) ? s.car : 0;
    foot = s.foot;
}

void Cancel(const std::string& folder) { if (session.owner == folder) Release(); }
void Clear() {
    Release();
    {
        std::lock_guard lock(camera_mu);
        if (camera_va && mem::Base()) mem::FreeSystem(camera_va);
        camera_va = 0;
    }
    last_status.clear();
    last_owner.clear();
    ticking = false;
    std::lock_guard lock(input_mu);
    latest = {};
}

void Capture(Input input) {
    std::lock_guard lock(input_mu);
    latest = input;
}

bool Active() { return local_inst.load() != 0; }
bool OnFoot() { return foot.load(); }
bool HideVehicle(uint32_t car) { return car && car == hidden.load(); }
bool Camera(float* matrix) {
    if (!OnFoot()) return false;
    std::lock_guard lock(camera_mu);
    std::copy(camera.begin(), camera.end(), matrix);
    return true;
}
uint32_t CameraForView(uint32_t manager, uint32_t view) {
    if (!OnFoot() || g_focus_paused || Opt().online_mode || cheats::IsNativeReplayPlaybackActive()) return 0;
    const auto& tel = Telemetry();
    if (tel.in_game_pause || tel.in_city_map || tel.in_save_screen || tel.race_intro || tel.race_countdown ||
        static_cast<UiContext>(tel.ui_context.load()) != UiContext::Gameplay) return 0;
    const auto players = Read32(0x00558814);
    const auto local = players ? Read32(players + 8) : 0;
    const auto mgr = local ? Read32(local + 0x54) : 0;
    if ((!manager && !view) || !mgr || safe_mem::Read8(mgr + 0x68) || (manager && manager != mgr) ||
        (view && view != Read32(mgr + 0x0c))) return 0;
    std::lock_guard lock(camera_mu);
    if (camera_va) camera_passes.fetch_or(manager ? 1u : 2u);
    return camera_va;
}
bool OwnsTraffic(uint32_t ambient) {
    if (!ambient || !local_inst.load()) return false;
    if (occupied.load() == ambient) return true;
    for (auto& id : stopped) if (id.load() == ambient) return true;
    return false;
}
bool HasHiddenVehicle() { return hidden.load() != 0; }
bool IgnoreProbe(uint32_t exclude, uint32_t candidate) {
    // A probe's exclude instance is its source, not a body colliding with every candidate.
    if (!OnFoot()) return IgnoreCollision(exclude, candidate);
    return HasHiddenVehicle() && candidate && (candidate == local_inst.load() || candidate == collider_inst.load());
}
bool IgnoreCollision(uint32_t a, uint32_t b) {
    if (!a || !b || !HasHiddenVehicle()) return false;
    const auto local = local_inst.load(), other = collider_inst.load();
    const auto remote = occupied.load();
    if (a != local && a != other) std::swap(a,b);
    if (a != local && a != other) return false;
    return OnFoot() || (remote && b == remote + 0x24);
}

}  // namespace game::mods::player
