#include "game/mod_player.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#include "common/online_client.h"
#include "common/options.h"
#include "cpu/x86_context.h"
#include "game/aspect_fix.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/mod_cars.h"
#include "game/mod_log.h"
#include "game/mod_media.h"
#include "game/mod_lua_bindings.h"
#include "game/mod_scale.h"
#include "game/mod_vehicle.h"
#include "game/touch_context.h"

extern "C" void sub_002A73C0(X86Context&, uint8_t*);
extern "C" void sub_002A2B30(X86Context&, uint8_t*);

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

struct Bounds {
    float width = 1.12f, length = 2.35f;
    bool bike = false;
};
Bounds PersonalBounds(int type) {
    return type == 5 || type == 6 || type == 10 ? Bounds{.55f,1.4f,true} : Bounds{};
}

struct DriveProfile {
    int type;
    float top, accel, brake, drag, grip, loss, wheelbase, steering, traffic_speed;
    bool operator==(const DriveProfile&) const = default;
};

bool InsideVehicle(Vec pos, const Matrix34& frame, Bounds b) {
    const Vec d = pos - Position(frame);
    return std::abs(d.y) < 1.6f &&
           std::abs(d.x * frame[0] + d.z * frame[2]) < b.width &&
           std::abs(d.x * frame[6] + d.z * frame[8]) < b.length;
}

struct Traffic {
    uint32_t address, type, slot;
    Matrix34 matrix;
    float speed;
    uint32_t id = 0;
    Vec velocity{};
    float acceleration = 0;
    Bounds bounds{};
    std::optional<DriveProfile> profile;
    bool crashing = false;
    float hold = 0;
    Vec visual{};
    Matrix34 rendered{};
    bool filtered = false, supported = false;
    float ground_offset = 0, wheel = 0, smoothing = 0, correction = 0;
    bool scripted = false, stepped = false;
    const char* task = "native";
    float task_time = 0, look_time = 0, look_yaw = 0;
    Vec command{};
    const char* stimulus = nullptr;
    Vec source{};
    float event_time = 0;
};

// These are per-district spawn targets, separate from the saved race options.
// Both managers can replace their tables when the city changes.
struct Population {
    struct Target { float original, applied; };
    uint32_t manager = 0, table = 0;
    std::vector<Target> targets;

    bool Set(bool pedestrians, float scale) {
        const auto root = Read32(pedestrians ? 0x0053891c : 0x005587e0);
        const auto mgr = pedestrians && root ? Read32(root) : root;
        const unsigned field = pedestrians ? 0x1c : 0x2c;
        if (!CanAccess(mgr, 0x30)) return false;
        const auto count = safe_mem::Read16(mgr + (pedestrians ? 0x20 : 0x28));
        const auto data = Read32(mgr + field);
        // sub_222770 stores the rounded, capped ped target in byte 1.
        // sub_2B93C0 stores the road length times density at +0x28.
        const unsigned stride = pedestrians ? 3 : 0x34;
        if (!count || count > 4096 || !CanAccess(data, count * stride)) return false;
        if (mgr != manager || data != table || count != targets.size()) {
            if (scale == 1) { targets.clear(); return true; }
            manager = mgr;
            table = data;
            targets.assign(count, {-1, -1});
        }
        for (unsigned i = 0; i < count; ++i) {
            auto& target = targets[i];
            const auto address = data + stride*i + (pedestrians ? 1 : 0x28);
            const float value = pedestrians ? float(safe_mem::Read8(address)) : ReadF32(address);
            if (!(value >= 0 && value <= (pedestrians ? 127.f : 10000.f))) continue;
            // Preserve a new target written by the game since our last change.
            if (value != target.applied) target.original = value;
            const float scaled = target.original * scale;
            target.applied = pedestrians ? std::round(scaled) : scaled;
            if (value == target.applied) continue;
            if (pedestrians) {
                const auto amount = static_cast<uint8_t>(target.applied);
                std::memcpy(kernel::HostPtr(address), &amount, sizeof(amount));
            } else {
                std::memcpy(kernel::HostPtr(address), &target.applied, sizeof(float));
            }
        }
        if (scale == 1) targets.clear();
        return true;
    }
};

struct VehicleHit {
    Vec velocity{};
    float speed = 0;
    uint32_t id = 0;
};
struct Entry {
    uint32_t token = 0, address = 0, type = 0, id = 0;
    float side = 0, age = 0;
    float lateral = 1.38f, forward = .32f;
    Vec start{};
};
struct Stop { uint32_t address = 0, type = 0, id = 0; float seconds = 0; };
struct Session {
    std::string owner, dir;
    uint32_t car = 0, event = 0, instance = 0, ambient = 0, model = 0, ambient_id = 0;
    bool foot = true, parked_car = false, mute_radio = false;
    bool wheel_ground = false;
    bool crouch = false, look_back = false;
    float lift = 0, vertical_speed = 0, log_delay = 0;
    float previous_speed = 0;
    bool tracking_speed = false;
    unsigned camera_log = 0;
    Vec feet{};
    float yaw = 0, pitch = -.12f, distance = 3.5f, heading = 0, zoom = 1;
    Matrix34 car_frame{}, personal_frame{};
    Matrix34 last_car{};
    Bounds personal{};
    std::optional<DriveProfile> personal_profile;
    float drive_speed = 0;
    bool driving_profile = false;
    Vec exit_velocity{};
    float exit_time = 0;
    bool swept_car = false, previewed = false;
    Entry target{};
    int vehicle_class = -1;
    std::array<Stop, 8> stops{};
    Population pedestrians, vehicles;
    VehicleHit hit{};
    Vec last_feet{};
    bool tracking_feet = false, population_set = false;
    bool own_engine = false, scanned_peds = false;
    std::array<uint32_t, 8> engine_cars{};
    unsigned queries = 0, ground_alignments = 0, projections = 0;
    unsigned steps = 0, events = 0, inspections = 0, spawned = 0;
    Matrix34 view{};
    bool view_valid = false;
};

// Only the Lua thread mutates a session. Hooks observe published IDs and matrices.
Session session;
std::atomic<uint32_t> hidden{}, occupied{}, local_inst{}, collider_inst{};
std::atomic<uint32_t> custom_engine{};
std::array<std::atomic<uint32_t>, 8> traffic_engines{};
std::array<std::atomic<uint32_t>, 8> stopped{};
std::array<std::atomic<uint64_t>, 256> held_peds{};
std::atomic<unsigned> held_count{};
std::atomic<bool> foot{}, mute_radio{};
std::atomic<int> driving_kind{-1}; // -1: native, 0: car, 1: bike
struct DriveTurn {
    uint32_t ics = 0;
    float yaw_rate = 0;
    bool stabilize = false;
};
thread_local DriveTurn drive_turn;
std::atomic<float> camera_zoom{1};
std::mutex input_mu, camera_mu, parking_mu;
Matrix34 parked_frame{};
uint32_t parked_id = 0, next_token = 0;
Input latest, controls;
Matrix34 camera;
uint32_t camera_va = 0;
std::atomic<unsigned> camera_passes{};
bool ticking = false, claimed = false, paused = false, moved = false, transitioned = false;
bool started = false, tried_start = false, tried_traffic = false, tried_exit = false, adjusted = false;
float dt, turn, tilt;
int casts;
std::vector<Traffic> traffic, previous_traffic;
std::vector<Traffic> pedestrians, previous_peds;
uint32_t next_actor = 0;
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
    drive_turn = {};
    driving_kind = -1;
    camera_zoom = 1;
    custom_engine = 0;
    for (auto& a : traffic_engines) a = 0;
    media::CancelCruise();
    if (!session.pedestrians.targets.empty()) session.pedestrians.Set(true, 1);
    if (!session.vehicles.targets.empty()) session.vehicles.Set(false, 1);
    session = {};
    foot = false;
    mute_radio = false;
    {
        std::lock_guard lock(parking_mu);
        parked_id = 0;
    }
    camera_passes = 0;
    hidden = occupied = local_inst = collider_inst = 0;
    held_count = 0;
    for (auto& id : stopped) id = 0;
    claimed = false;
    traffic.clear();
    previous_traffic.clear();
    pedestrians.clear();
    previous_peds.clear();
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
Vec CameraPivot(float yaw) {
    const Vec eye = Feet() + Vec{0, EyeHeight(), 0};
    return session.distance == 0 ? eye : eye + Right(yaw) * .34f;
}

void Track(Traffic& t, const std::vector<Traffic>& previous, bool pedestrian) {
    t.visual = Position(t.matrix);
    const auto it = std::find_if(previous.begin(),previous.end(),[&](const Traffic& last) {
        return last.address == t.address && last.type == t.type &&
               (last.slot == t.slot || t.crashing || last.crashing);
    });
    if (it != previous.end()) {
        const auto travel = Position(t.matrix)-Position(it->matrix);
        const bool physical = t.crashing || it->crashing || t.address == session.ambient;
        const float limit = pedestrian ? 15 : physical ? 150 :
            std::max(std::abs(t.speed),std::abs(it->speed))*2+2;
        if (travel.Length() <= .75f+dt*limit) {
            t.id = it->id;
            if (pedestrian) {
                t.task_time = std::max(0.f,it->task_time-dt);
                if (t.task_time) { t.task = it->task; t.command = it->command; }
                t.look_yaw = it->look_yaw;
                t.look_time = std::max(0.f,it->look_time-dt);
                t.event_time = std::max(0.f,it->event_time-dt);
                if (t.event_time) { t.stimulus = it->stimulus; t.source = it->source; }
            }
            t.rendered = it->rendered;
            t.filtered = it->filtered;
            t.supported = it->supported;
            t.ground_offset = it->ground_offset;
            t.wheel = it->wheel;
            t.smoothing = it->smoothing;
            t.correction = it->correction;
            if (!pedestrian && t.smoothing > 0) {
                // Filter the current phase before Lua chooses the wheel frame. Use
                // the shortest interval across the native counter's 127 -> 0 wrap.
                const float phase = (safe_mem::Read16(t.address+0x140)&127)/128.f;
                t.wheel += std::remainder(phase-t.wheel,1.f)*(1-std::exp(-dt/t.smoothing));
                t.wheel -= std::floor(t.wheel);
            }
            t.bounds = it->bounds;
            t.profile = it->profile;
            t.hold = std::max(0.f,it->hold-dt);
            t.velocity = travel*(1.f/dt);
            if (pedestrian) {
                t.speed = std::hypot(t.velocity.x,t.velocity.z);
                t.visual = it->visual;
            }
            t.acceleration = (std::abs(t.speed)-std::abs(it->speed))/dt;
            return;
        }
    }
    if (!++next_actor) ++next_actor;
    t.id = next_actor;
}

void ScanTraffic() {
    previous_traffic.swap(traffic);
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
        const bool crash = Read32(a + 0x13c) != 0;
        if (idx == 0xffff || safe_mem::Read8(states + idx, 255) > 2 ||
            (!crash && !Read32(a + 0xfc))) continue;
        const auto model = Read32(a + 0x138);
        if (!CanAccess(model, 0x298) || Read32(model + 0x294) == 6 || Read32(a + 0xec)) continue;
        // +FC is the current lane. The physics slot survives lane changes.
        Traffic t{a, model, idx, {}, ReadF32(a + 0xe0)};
        t.crashing = crash;
        if (!ValidFrame(a + 0x34, t.matrix) || !(std::abs(t.speed) < 300)) continue;
        Track(t,previous_traffic,false);
        traffic.push_back(t);
    }
}

void RunPedTask(Traffic& t);

void ScanPedestrians() {
    if (session.scanned_peds) return;
    session.scanned_peds = true;
    pedestrians.clear();
    const auto origin = session.foot ? Feet() : Position(session.car_frame);
    for (const auto& previous : previous_peds) {
        if (!previous.scripted || (Position(previous.matrix)-origin).Length() > 150) continue;
        auto& t = pedestrians.emplace_back(previous);
        t.hold = std::max(0.f,t.hold-dt);
        t.task_time = std::max(0.f,t.task_time-dt);
        if (!t.task_time) t.task = "native";
        t.look_time = std::max(0.f,t.look_time-dt);
        t.event_time = std::max(0.f,t.event_time-dt);
        if (!t.event_time) t.stimulus = nullptr;
        t.stepped = false;
        t.velocity = {};
        t.speed = 0;
    }
    const auto mgr = Read32(Read32(0x0053891c));
    if (!CanAccess(mgr,0x100) || !safe_mem::Read8(mgr+0xfc) || !safe_mem::Read8(mgr+0xfd)) {
        for (auto& p : pedestrians) RunPedTask(p);
        return;
    }
    // sub_00226260 updates both lists. A pedestrian can change lists
    // without changing its drawable or character.
    for (auto offset : {0xa0u, 0xc4u}) {
        const auto list = Read32(mgr + offset);
        const auto count = safe_mem::Read16(mgr + offset + 4);
        if (!count || count > held_peds.size() || !CanAccess(list,count*4)) continue;
        for (unsigned i=0; i<count && pedestrians.size()<held_peds.size(); ++i) {
            const auto a = Read32(list+4*i);
            if (!CanAccess(a,0x190) || Read32(a+0x14) != 0x46e95c || (Read32(a+0x148)&0x30)) continue;
            if (std::any_of(pedestrians.begin(), pedestrians.end(),
                            [a](const Traffic& p) { return p.address == a; })) continue;
            Traffic t{a,Read32(a+0xc8),0,{},0};
            if (!ValidFrame(a+0xe4,t.matrix)) continue;
            Track(t,previous_peds,true);
            pedestrians.push_back(t);
        }
    }
    for (auto& p : pedestrians) RunPedTask(p);
}

// Sweep the relative motion of the player's feet through the car's local
// bounds. A fast car can cross the entire player between two Cruise ticks.
bool CrossesVehicle(Vec start, Vec finish, const Matrix34& prev, const Matrix34& now, Vec travel, Bounds bounds) {
    float enter = 0, leave = 1;
    bool approaching = false;
    auto slab = [&](float a, float b, float low, float high, float motion) {
        if (std::abs(b-a) < .00001f) return a >= low && a <= high;
        const float u = (low-a)/(b-a), v = (high-a)/(b-a);
        if (std::min(u,v) > enter) {
            enter = std::min(u,v);
            // The car must move into the player on the face they cross.
            approaching = (a-b) * motion > 0;
        }
        leave = std::min(leave, std::max(u,v));
        return enter <= leave;
    };
    auto horizontal = [&](int i, float extent) {
        const Vec a{prev[i], 0, prev[i+2]}, b{now[i], 0, now[i+2]};
        return slab(start.Dot(a), finish.Dot(b), -extent, extent, travel.Dot(b));
    };
    return slab(start.y, finish.y, -1.6f, 1.22f, 0) &&
           horizontal(0, bounds.width) && horizontal(6, bounds.length) && approaching;
}

void DetectVehicleHit() {
    auto& s = session;
    s.hit = {};
    const auto feet = Feet();
    if (s.foot && s.tracking_feet && !transitioned) {
        auto old = previous_traffic.begin();
        for (const auto& t : traffic) {
            while (old != previous_traffic.end() && old->address < t.address) ++old;
            if (old == previous_traffic.end() || old->address != t.address ||
                old->id != t.id || t.address == s.ambient) continue;
            const Vec travel = Position(t.matrix) - Position(old->matrix);
            const float speed = std::max(std::abs(t.speed), std::abs(old->speed));
            // Reject pool recycling and teleports. Use the measured direction
            // for reversing cars, turns and sideways movement after a crash.
            if (speed == 0 && !Read32(t.address + 0x13c)) continue;
            const Vec before = s.last_feet - Position(old->matrix);
            const Vec after = feet - Position(t.matrix);
            if (!CrossesVehicle(before,after,old->matrix,t.matrix,travel,t.bounds)) continue;
            const Vec v{t.velocity.x, 0, t.velocity.z};
            const float horizontal = v.Length();
            if (horizontal <= s.hit.speed || horizontal >= 300) continue;
            s.hit = {v, horizontal, t.id};
        }
    }
    s.last_feet = feet;
    s.tracking_feet = s.foot;
}

Traffic* Find(uint32_t address, uint32_t type) {
    for (auto& t : traffic) if (t.address == address && t.type == type) return &t;
    return nullptr;
}

const DriveProfile* DrivingProfile() {
    if (session.foot) return nullptr;
    if (!session.ambient) return session.personal_profile ? &*session.personal_profile : nullptr;
    const auto* t = Find(session.ambient, session.model);
    return t && t->profile ? &*t->profile : nullptr;
}

void PublishDriveKind(const DriveProfile* profile) {
    driving_kind = profile ? int(PersonalBounds(profile->type).bike) : -1;
}

int PersonalClass() {
    return session.personal_profile ? session.personal_profile->type : session.vehicle_class;
}

int TrafficClass(const Traffic& t) {
    return t.profile ? t.profile->type : int(Read32(t.type+0x294));
}

bool Available(lua_State* L) {
    return ticking && claimed && session.owner == lua_tostring(L, lua_upvalueindex(1));
}

bool BesideVehicle(const Matrix34& m, uint32_t ignore, Vec& dest,
                   bool wheel_contact = false, float fallback_y = 0, Bounds bounds = {}, bool bail = false) {
    const auto center = Position(m);
    const auto yaw = std::atan2(-m[6], m[8]);
    const float side = bounds.width + (bounds.bike ? .35f : .53f), end = bounds.length + .55f;
    for (const auto offset : {Right(yaw) * -side, Right(yaw) * side,
                              Forward(yaw, 0) * -end, Forward(yaw, 0) * end}) {
        Vec hit;
        const auto origin = center + Vec{0,.7f,0};
        dest = center + offset;
        if (Ray(origin, origin + offset, hit)) continue;
        if (!Ground(dest, .8f, bail ? 6.f : 2.5f, collider_inst.load())) {
            // Across a road seam the wheels can still support the car even
            // when no probe under the exit point finds a triangle.
            if (!wheel_contact || !std::isfinite(fallback_y)) continue;
            dest.y = fallback_y;
        }
        if (session.parked_car && InsideVehicle(dest, session.personal_frame, session.personal)) continue;
        if (std::none_of(traffic.begin(), traffic.end(), [&](const Traffic& t) {
                return t.address != ignore && InsideVehicle(dest, t.matrix,t.bounds);
            })) return true;
    }
    return false;
}

int VehicleClass() {
    const int type = cars::CurrentVehicleClass();
    if (type >= 0) return type;
    return Telemetry().is_bike ? 6 : -1;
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
    if (!CanAccess(car, 0x24)) return Status(L, "waiting for local vehicle");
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
        bool wheel_ground = false;
        const float rest_y = Position(frame).y - cheats::ReadVehInstRestClearance(sim, collider);
        if (!Ground(spawn, 1.2f, 3.0f, Read32(collider + 4))) {
            // A wheel can still have support across a seam in the road.
            bool airborne;
            if (frame[4] < .72f || !vehicle::ReadAirborne(sim, airborne) || airborne) {
                session.feet = spawn;
                return Status(L, "no walkable ground at vehicle; retrying");
            }
            wheel_ground = true;
        }
        collider_inst = Read32(collider + 4);
        ScanTraffic();
        session.vehicle_class = VehicleClass();
        session.personal = PersonalBounds(session.vehicle_class);
        if (!BesideVehicle(frame, 0, spawn, wheel_ground, rest_y,session.personal)) {
            collider_inst = 0;
            return Status(L, "no clear space beside vehicle; retrying");
        }
        session.owner = name;
        session.dir = lua_tostring(L, lua_upvalueindex(2));
        session.event = event;
        session.car = car;
        session.instance = inst;
        session.feet = spawn;
        session.parked_car = true;
        session.personal_frame = frame;
        session.wheel_ground = wheel_ground;
        session.yaw = std::atan2(-frame[6], frame[8]);
        started = true;
    }
    session.last_car = session.car_frame;
    session.car_frame = session.foot ? session.personal_frame : frame;
    if (!session.foot) session.yaw = std::atan2(-frame[6], frame[8]);
    local_inst = inst;
    collider_inst = Read32(collider + 4);
    if (!started) ScanTraffic();
    const auto* occupied_car = Find(session.ambient, session.model);
    if (session.ambient && (!occupied_car || occupied_car->id != session.ambient_id)) {
        if (!session.foot) {
            Vec dest;
            if (!BesideVehicle(frame, 0, dest)) return Status(L, "lost traffic vehicle");
            session.foot = true;
            session.feet = dest;
            session.car_frame = session.personal_frame;
            transitioned = true;
        }
        session.ambient = session.ambient_id = 0;
        session.driving_profile = false;
    }
    DetectVehicleHit();
    session.target.age += dt;
    for (auto& s : session.stops) {
        if (!s.address) continue;
        s.seconds -= dt;
        const auto* t = Find(s.address, s.type);
        if (s.seconds <= 0 || !t || t->id != s.id || Read32(s.address + 0x13c)) s = {};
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

float AnimationDt() {
    // sub_20B6F0 saves the complete scaled frame before capping the physics step.
    const float frame = ReadF32(0x004b2d4c);
    return frame > 0 && frame <= .25f ? frame : dt;
}

Vec LinearVelocity(uint32_t ics) {
    return {ReadF32(ics+0x44), ReadF32(ics+0x48), ReadF32(ics+0x4c)};
}

int State(lua_State* L) {
    if (!Start(L)) return 0;
    session.mute_radio = false;
    if (lua_istable(L, 1)) {
        lua_pushliteral(L, "mute_radio");
        lua_rawget(L, 1);
        session.mute_radio = lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
    lua_createtable(L, 0, 22);
    Coordinates(L, session.foot ? Feet() : Position(session.car_frame));
    Number(L, "yaw", session.yaw);
    Number(L, "pitch", session.pitch);
    Number(L, "zoom", CameraZoom());
    Number(L, "dt", dt);
    Number(L,"animation_dt",AnimationDt());
    Number(L, "steer", controls.steer);
    Number(L, "forward", controls.forward);
    Flag(L, "weight_transfer", Telemetry().weight_transfer_held.load());
    Number(L, "turn", turn);
    Number(L, "tilt", tilt);
    const auto* profile = DrivingProfile();
    const auto* active_car = Find(session.ambient, session.model);
    const bool takeover = !session.foot && active_car;
    Number(L, "personal_class", PersonalClass());
    Number(L, "vehicle_class", takeover ? TrafficClass(*active_car) : PersonalClass());
    Flag(L, "bike", takeover ? active_car->bounds.bike : session.personal.bike);
    Flag(L, "profiled", profile != nullptr);
    float speed = Telemetry().speed_kmh.load();
    if (!session.foot) {
        const auto sim = Read32(session.car + 8);
        const auto& m = session.car_frame;
        Number(L, "vehicle_pitch", std::asin(std::clamp(-m[7], -1.f, 1.f)));
        Number(L, "vehicle_roll", std::atan2(-m[1], m[4]));
        const auto ics = Read32(Read32(sim + 0x68) + 0x10);
        const auto velocity = LinearVelocity(ics);
        if (velocity.Length() < 200) {
            const float forward_speed = velocity.Dot(Forward(session.yaw,0));
            Number(L,"forward_speed",forward_speed);
            if (profile) speed = std::abs(forward_speed)*3.6f;
        }
        bool airborne;
        if (vehicle::ReadAirborne(sim, airborne)) {
            Flag(L, "airborne", airborne);
            if (Read32(sim+0x18)==2 && (takeover ? active_car->bounds.bike : session.personal.bike)) {
                const auto wheels = Read32(sim+0x1c);
                const int contacts = safe_mem::Read8(Read32(wheels)+0x165) + safe_mem::Read8(Read32(wheels+4)+0x165);
                Flag(L, "wheelie", contacts==1 && m[7]<-.06f);
                Flag(L, "stoppie", contacts==1 && m[7]>.06f);
            }
        }
        const auto audio = Read32(session.car + 0x10);
        const float rev = audio ? ReadF32(audio + 0x18) : 0;
        if (!profile && audio && rev >= 0 && rev <= 1) Number(L, "engine_rev", rev);
    }
    Number(L, "speed", speed);
    Flag(L, "started", started);
    Flag(L, "on_foot", session.foot);
    Flag(L, "traffic", !session.foot && session.ambient);
    if (active_car) {
        lua_pushinteger(L, active_car->id);
        lua_setfield(L, -2, "traffic_id");
    }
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
        if (session.foot && InsideVehicle(pos, t.matrix,t.bounds)) {
            impact = std::max(impact, std::abs(t.speed));
        }
    }
    Number(L, "nearest", nearby);
    Number(L, "contact_speed", session.foot ? impact : 0);
    if (session.foot && !transitioned && session.hit.speed > 0) {
        lua_createtable(L, 0, 4);
        lua_pushinteger(L, session.hit.id);
        lua_setfield(L, -2, "id");
        Number(L, "vx", session.hit.velocity.x);
        Number(L, "vz", session.hit.velocity.z);
        Number(L, "speed", session.hit.speed);
        lua_setfield(L, -2, "vehicle_hit");
    }
    return 1;
}

const Traffic* Actor(lua_Integer id, const std::vector<Traffic>& list) {
    for (const auto& t : list) if (id == t.id) return &t;
    return nullptr;
}

VehicleHit PedestrianImpact(const Traffic& ped) {
    VehicleHit hit;
    const auto* old = Actor(ped.id,previous_peds);
    if (!old) return hit;
    auto sweep = [&](const Matrix34& before, const Matrix34& after, Bounds b, uint32_t id) {
        auto travel = Position(after)-Position(before);
        travel.y = 0;
        const float speed = travel.Length()/dt;
        if (speed <= hit.speed || speed > 150) return;
        if (CrossesVehicle(Position(old->matrix)-Position(before),Position(ped.matrix)-Position(after),
                           before,after,travel,b)) hit = {travel*(1.f/dt),speed,id};
    };
    if (session.swept_car && !session.foot) {
        auto* t = Find(session.ambient,session.model);
        sweep(session.last_car,session.car_frame,t ? t->bounds : session.personal,t ? t->id : 0);
    }
    auto prev = previous_traffic.begin();
    for (const auto& t : traffic) {
        if (t.address == session.ambient) continue;
        while (prev != previous_traffic.end() && prev->address < t.address) ++prev;
        if (prev != previous_traffic.end() && prev->id == t.id)
            sweep(prev->matrix,t.matrix,t.bounds,t.id);
    }
    return hit;
}

int HoldPedestrian(lua_State* L) {
    if (!Available(L)) return 0;
    const auto id = luaL_checkinteger(L,1);
    const float seconds = luaL_checknumber(L,2);
    if (!(seconds >= 0 && seconds <= 30)) return 0;
    ScanPedestrians();
    for (auto& t : pedestrians) if (t.id == id) {
        t.hold = seconds;
        if (seconds > 0) { t.task_time = 0; t.task = "native"; t.look_time = 0; }
        lua_pushboolean(L,true);
        return 1;
    }
    return 0;
}

Traffic* Ped(lua_State* L) {
    if (!Available(L) || session.inspections >= 2048) return nullptr;
    ++session.inspections;
    ScanPedestrians();
    const auto id = luaL_checkinteger(L,1);
    for (auto& p : pedestrians) if (p.id == id) return &p;
    return nullptr;
}

void PedFields(lua_State* L, const Traffic& t) {
    Flag(L,"held",t.hold > 0);
    Flag(L,"scripted",t.scripted);
    lua_pushstring(L,t.task); lua_setfield(L,-2,"task");
    Number(L,"remaining",t.task_time);
    if (t.look_time > 0) Number(L,"look_yaw",t.look_yaw);
    if (t.stimulus) {
        lua_createtable(L,0,4);
        lua_pushstring(L,t.stimulus); lua_setfield(L,-2,"kind");
        Coordinates(L,t.source);
        lua_setfield(L,-2,"event");
    }
    if (!t.scripted) {
        // sub_2248A0 dispatches movement and reaction states; expose their raw codes.
        Number(L,"native_state",Read32(t.address+0x168));
        Number(L,"native_reaction",Read32(t.address+0x170));
    }
}

int PedState(lua_State* L) {
    auto* t = Ped(L);
    if (!t) return 0;
    lua_createtable(L,0,16);
    Number(L,"id",t->id);
    Coordinates(L,Position(t->matrix));
    Number(L,"speed",t->speed); Number(L,"vx",t->velocity.x); Number(L,"vz",t->velocity.z);
    Number(L,"yaw",std::atan2(-t->matrix[6],t->matrix[8]));
    PedFields(L,*t);
    return 1;
}

int PedPath(lua_State* L) {
    auto* t = Ped(L);
    if (!t || t->scripted) return 0;
    // sub_22AE30 advances the position at +8 toward the waypoint at +10.
    const auto path = Read32(t->address+0xd0);
    if (!CanAccess(path,0x50) || Read32(path) != t->address || Read32(path+8) != t->address+0x108) return 0;
    const auto goal = Read32(path+0x10);
    if ((goal != path+0x14 && goal != path+0x38) || !CanAccess(goal,12)) return 0;
    Vec dest{ReadF32(goal),ReadF32(goal+4),ReadF32(goal+8)};
    const float distance = (dest-Position(t->matrix)).Length();
    if (!(distance > .01f && distance < 150)) return 0;
    lua_createtable(L,0,4);
    Coordinates(L,dest); Number(L,"distance",distance);
    return 1;
}

int PedLook(lua_State* L) {
    auto* t = Ped(L);
    const float x = luaL_checknumber(L,2), z = luaL_checknumber(L,3), seconds = luaL_checknumber(L,4);
    if (!t || !(seconds >= 0 && seconds <= 30 && std::abs(x)<1e5 && std::abs(z)<1e5)) return 0;
    t->look_yaw = std::atan2(x-t->matrix[9],t->matrix[11]-z);
    t->look_time = seconds;
    lua_pushnumber(L,t->look_yaw);
    return 1;
}

int PedEvent(lua_State* L) {
    if (!Available(L) || session.events >= 16) return 0;
    static const char* const kinds[] = {"aim","shot","blast","traffic","hijack",nullptr};
    const int kind = luaL_checkoption(L,1,nullptr,kinds);
    const Vec pos{float(luaL_checknumber(L,2)),float(luaL_checknumber(L,3)),float(luaL_checknumber(L,4))};
    const float radius = luaL_checknumber(L,5);
    const auto select = luaL_optinteger(L,6,0);
    if (!(radius > 0 && radius <= 150 && (pos-(session.foot ? Feet() : Position(session.car_frame))).Length() <= 250)) return 0;
    ++session.events;
    ScanPedestrians();
    int count = 0;
    for (auto& t : pedestrians) {
        if ((select && select != t.id) || (Position(t.matrix)-pos).Length() > radius) continue;
        if (t.stimulus && kind==0 && std::strcmp(t.stimulus,"aim")) continue;
        t.stimulus = kinds[kind]; t.source = pos; t.event_time = .35f;
        ++count;
    }
    lua_pushinteger(L,count);
    return 1;
}

int Nearby(lua_State* L, bool peds) {
    const float radius = luaL_optnumber(L,1,50);
    const auto limit = luaL_optinteger(L,2,16);
    if (!Available(L) || !(radius > 0 && radius <= 150) || limit < 1 || limit > (peds ? 256 : 128) ||
        session.queries >= 8) return 0;
    ++session.queries;
    if (peds) ScanPedestrians();
    const Vec origin = session.foot ? Feet() : Position(session.car_frame);
    std::array<std::pair<float,size_t>,256> distances;
    const auto& list = peds ? pedestrians : traffic;
    size_t n = 0;
    for (size_t i=0; i<list.size(); ++i) {
        const float distance = (Position(list[i].matrix)-origin).Length();
        if (distance <= radius) distances[n++] = {distance,i};
    }
    const auto take = std::min(n,size_t(limit));
    std::partial_sort(distances.begin(),distances.begin()+take,distances.begin()+n);
    lua_createtable(L,int(take),0);
    for (size_t i=0; i<take; ++i) {
        const auto& t = list[distances[i].second];
        lua_createtable(L,0,peds ? 8 : 16);
        lua_pushinteger(L,t.id);
        lua_setfield(L,-2,"id");
        Coordinates(L,Position(t.matrix));
        Number(L,"distance",distances[i].first);
        Number(L,"yaw",std::atan2(-t.matrix[6],t.matrix[8]));
        Number(L,"speed",t.speed);
        Number(L,"vx",t.velocity.x);
        Number(L,"vz",t.velocity.z);
        if (peds) {
            PedFields(L,t);
            const auto hit = PedestrianImpact(t);
            if (hit.speed > 0) {
                lua_createtable(L,0,4);
                lua_pushinteger(L,hit.id);
                lua_setfield(L,-2,"id");
                Number(L,"vx",hit.velocity.x);
                Number(L,"vz",hit.velocity.z);
                Number(L,"speed",hit.speed);
                lua_setfield(L,-2,"vehicle_hit");
            }
        } else {
            Number(L,"acceleration",t.acceleration);
            Number(L,"vehicle_class",TrafficClass(t));
            Number(L,"native_class",Read32(t.type+0x294));
            Flag(L,"bike",t.bounds.bike);
            Flag(L,"profiled",t.profile.has_value());
            // The native update checks this threshold before consulting +B2.
            Flag(L,"stopped",std::abs(t.speed) < .1f);
            Flag(L,"slowing",t.acceleration < 0);
            Flag(L,"ai_stopped",safe_mem::Read8(t.address+0xb2)!=0);
            Flag(L,"crashing",Read32(t.address+0x13c)!=0);
            Flag(L,"controlled",t.address==session.ambient);
            Flag(L,"parked",t.address==session.ambient && session.foot);
            Flag(L,"hit_player",session.hit.id==t.id);
            const float phase = (safe_mem::Read16(t.address+0x140)&127)/128.f;
            Number(L,"wheel_phase",phase);
            Number(L,"visual_wheel",t.filtered ? t.wheel : phase);
            if (t.filtered) {
                Number(L,"jitter",t.correction);
                Flag(L,"grounded",t.supported);
            }
            Flag(L,"held",std::any_of(session.stops.begin(),session.stops.end(),
                [&](const Stop& s){return s.address == t.address;}));
        }
        lua_rawseti(L,-2,i+1);
    }
    return 1;
}
int Cars(lua_State* L) { return Nearby(L,false); }
int People(lua_State* L) { return Nearby(L,true); }

int VehicleProfile(lua_State* L) {
    if (!Available(L)) return 0;
    lua_Integer id;
    if (lua_isinteger(L,1)) id = lua_tointeger(L,1);
    else {
        if (session.foot || lua_type(L,1)!=LUA_TSTRING) return 0;
        size_t n;
        const auto* key = lua_tolstring(L,1,&n);
        if (std::string_view(key,n)!="active") return 0;
        id = session.ambient_id;
    }
    const auto* found = id ? Actor(id,traffic) : nullptr;
    if (id && !found) return 0;
    auto* t = found ? &traffic[found-traffic.data()] : nullptr;
    auto& profile = t ? t->profile : session.personal_profile;
    auto& bounds = t ? t->bounds : session.personal;
    if (lua_gettop(L) == 1) {
        if (!profile) return 0;
        const auto& p = *profile;
        lua_createtable(L,0,12);
        Number(L,"vehicle_class",p.type);
        Number(L,"half_width",bounds.width); Number(L,"half_length",bounds.length);
        Number(L,"top",p.top); Number(L,"accel",p.accel); Number(L,"brake",p.brake);
        Number(L,"drag",p.drag); Number(L,"grip",p.grip); Number(L,"loss",p.loss);
        Number(L,"wheelbase",p.wheelbase); Number(L,"steering",p.steering);
        if (p.traffic_speed) Number(L,"traffic_speed",p.traffic_speed);
        return 1;
    }
    if (lua_gettop(L) != 2) return 0;
    std::optional<DriveProfile> next;
    Bounds shape = t ? Bounds{} : PersonalBounds(session.vehicle_class);
    if (!lua_isnil(L,2)) {
        if (!lua_istable(L,2)) return 0;
        auto value = [L](const char* key, float fallback = NAN) {
            lua_pushstring(L,key);
            const int type = lua_rawget(L,2);
            const float result = type == LUA_TNUMBER ? float(lua_tonumber(L,-1)) : type == LUA_TNIL ? fallback : NAN;
            lua_pop(L,1);
            return result;
        };
        const float type = value("vehicle_class");
        if (!(type >= 0 && type <= 10 && std::floor(type)==type) || type==7 || type==8) return 0;
        shape = PersonalBounds(int(type));
        shape.width = value("half_width",shape.width);
        shape.length = value("half_length",shape.length);
        DriveProfile p{int(type), value("top"), value("accel"), value("brake"), value("drag"), value("grip"),
                       value("loss"), value("wheelbase",shape.length*1.2f), value("steering",35), value("traffic_speed",0)};
        if (!(shape.width >= .4f && shape.width <= 2 && shape.length >= .75f && shape.length <= 5 &&
              p.top >= 18 && p.top <= 504 && p.accel >= .1f && p.accel <= 60 && p.brake >= .1f && p.brake <= 40 &&
              p.drag >= 0 && p.drag <= .02f && p.grip >= .05f && p.grip <= 3 && p.loss >= .05f && p.loss <= 1 &&
              p.steering >= 5 && p.steering <= 65 && p.wheelbase >= .75f && p.wheelbase <= 2*shape.length &&
              p.traffic_speed >= 0 && p.traffic_speed <= p.top && (t || !p.traffic_speed))) return 0;
        next = p;
    }
    const bool driving = !session.foot && (t ? session.ambient == t->address : !session.ambient);
    if (driving && profile != next) {
        session.driving_profile = session.tracking_speed = false;
    }
    profile = next;
    bounds = shape;
    if (driving) PublishDriveKind(DrivingProfile());
    lua_pushboolean(L,true);
    return 1;
}

int VehicleBounds(lua_State* L) {
    if (!Available(L)) return 0;
    const auto id = luaL_checkinteger(L,1);
    const float width = luaL_checknumber(L,2), length = luaL_checknumber(L,3);
    if (!(width >= .4f && width <= 2 && length >= .75f && length <= 5)) return 0;
    const Bounds b{width,length,bool(lua_toboolean(L,4))};
    if (!id) {
        if (session.personal_profile && (b.bike != session.personal.bike || session.personal_profile->wheelbase>2*length)) return 0;
        session.personal = b;
    }
    else {
        auto it = std::find_if(traffic.begin(),traffic.end(),[&](const Traffic& t){return t.id == id;});
        if (it == traffic.end() || (it->profile && (b.bike != it->bounds.bike || it->profile->wheelbase>2*length))) return 0;
        it->bounds = b;
    }
    lua_pushboolean(L,true);
    return 1;
}

// Filter the pose only after probing the road. Preserve the last ground
// offset over a missed triangle, and re-orthogonalize the blended axes.
void FilterVehicle(Traffic& t, Matrix34& m, float seconds) {
    const auto source = Position(m);
    if (t.filtered && seconds > 0) {
        const float k = std::exp(-dt/seconds);
        auto blend = [&](int i) {
            Vec a{m[i],m[i+1],m[i+2]}, b{t.rendered[i],t.rendered[i+1],t.rendered[i+2]};
            return a+(b-a)*k;
        };
        auto cross = [](Vec a,Vec b) { return Vec{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; };
        auto up = blend(3), back = blend(6), right = cross(up,back);
        auto pos = blend(9);
        if (right.Length() > .1f && back.Length() > .1f) {
            right = right*(1/right.Length());
            back = back*(1/back.Length());
            up = cross(back,right);
            m = {right.x,right.y,right.z, up.x,up.y,up.z, back.x,back.y,back.z,pos.x,pos.y,pos.z};
        }
    }
    t.correction = (source-Position(m)).Length();
    t.rendered = m;
    t.smoothing = seconds;
    t.filtered = seconds > 0;
}

int Rider(lua_State* L) {
    if (!Available(L) || !session.personal.bike) return 0;
    auto frame = session.parked_car ? session.personal_frame : session.car_frame;
    Vec pos = Position(frame);
    const auto sim = Read32(session.car+8);
    const auto collider = Read32(sim+0x68);
    float clearance = cheats::ReadVehInstRestClearance(sim,collider);
    if (!(clearance >= 0 && clearance <= 2)) clearance = 0;
    for (int i=0; i<3; ++i) frame[9+i] -= clearance*frame[3+i];
    if (session.parked_car && Ground(pos,.8f,2.5f,collider_inst.load())) frame[10] = pos.y;
    media::RiderAnchor(session.dir.c_str(),frame.data(),session.car,session.parked_car ? -1.f : clearance);
    lua_pushboolean(L,true);
    return 1;
}

int Replace(lua_State* L) {
    if (!Available(L)) return 0;
    const auto id = luaL_checkinteger(L,1);
    const auto* t = Actor(id,traffic);
    const bool ped = id && !t;
    if (ped && !session.scanned_peds) ScanPedestrians();
    if (ped && !(t=Actor(id,pedestrians))) return 0;
    auto matrix = t ? t->matrix : session.parked_car ? session.personal_frame : session.car_frame;
    if (t && !ped && session.ambient == t->address && !session.foot) matrix = session.car_frame;
    const float seconds = luaL_optnumber(L,7,0);
    if (!(seconds >= 0 && seconds <= .25f)) return 0;
    if (ped) {
        auto& visual = pedestrians[t-pedestrians.data()].visual;
        const auto pos = Position(matrix);
        visual = seconds > 0 && !t->hold ? pos + (visual-pos)*std::exp(-dt/seconds) : pos;
        matrix[9] = visual.x;
        matrix[10] = visual.y;
        matrix[11] = visual.z;
    }
    if (!lua_isnoneornil(L,4) || (ped && t->look_time > 0)) {
        const float yaw = luaL_optnumber(L,4,t ? t->look_yaw : 0);
        if (!std::isfinite(yaw)) return 0;
        matrix = Scale3{}.World(-yaw,matrix[9],matrix[10],matrix[11]);
    }
    const float offset = luaL_optnumber(L,5,0);
    if (!(std::abs(offset)<=3)) return 0;
    auto* car = t && !ped ? &traffic[t-traffic.data()] : nullptr;
    const bool filter = car && car->address != session.ambient && seconds > 0;
    if (lua_toboolean(L,6) && session.ground_alignments < 129) {
        ++session.ground_alignments;
        Vec pos = Position(matrix);
        bool hit = Ground(pos, .8f, 2.5f, !t ? collider_inst.load() : ped ? 0 : t->address+0x24);
        if (filter) {
            if (hit) {
                const float delta = pos.y-matrix[10];
                car->ground_offset = car->supported ? car->ground_offset +
                    std::clamp(delta-car->ground_offset,-dt*2,dt*2) : delta;
                car->supported = true;
            }
            if (car->supported) matrix[10] += car->ground_offset;
        } else if (hit) matrix[10] = pos.y;
    } else if (car) car->supported = false;
    if (car) {
        if (!filter || !car->filtered) car->wheel = (safe_mem::Read16(car->address+0x140)&127)/128.f;
        if (!filter) car->supported = false;
        FilterVehicle(*car,matrix,filter ? seconds : 0);
    }
    matrix[10] += offset;
    const float frame = luaL_optnumber(L,3,0);
    const bool ok = media::ReplaceActor(lua_tostring(L,lua_upvalueindex(2)),luaL_checkinteger(L,2),
        frame,matrix.data(),t ? (t->scripted ? 0 : t->address+(ped ? 0x14 : 0x10)) : session.car,
        t ? t->id : UINT32_MAX,luaL_optnumber(L,8,frame),luaL_optnumber(L,9,1));
    lua_pushboolean(L,ok);
    if (!ok || !car || !filter) return 1;
    lua_createtable(L,0,4);
    Coordinates(L,Position(matrix));
    Number(L,"yaw",std::atan2(-matrix[6],matrix[8]));
    return 2;
}

int Engine(lua_State* L) {
    if (!Available(L)) return 0;
    const auto id = luaL_checkinteger(L,1);
    const auto* t = Actor(id,traffic);
    if (id == 0 ? session.foot : (!t || t->address == session.ambient)) return 0;
    const float gain = luaL_optnumber(L,3,1);
    if (!(gain >= 0 && gain <= 1)) return 0;
    // Audio Options (sub_18F160): SFX for traffic, Player Vehicle for the driver.
    const float sfx = ReadF32(id ? 0x0053f5dc : 0x0053f5e8);
    const bool one_shot = lua_toboolean(L,6);
    const bool ok = media::Engine(lua_tostring(L,lua_upvalueindex(2)),uint32_t(id),
        luaL_checkinteger(L,2),gain * (sfx >= 0 && sfx <= 1 ? sfx : 1),
        luaL_optnumber(L,4,1),luaL_optnumber(L,5,0),one_shot);
    if (!id && ok && !one_shot) session.own_engine = true;
    if (t && ok) {
        for (auto& a : session.engine_cars) {
            if (a == t->address) break;
            if (!a) { a = t->address; break; }
        }
    }
    lua_pushboolean(L,ok);
    return 1;
}

int SetPopulation(lua_State* L) {
    if (!Available(L) || session.population_set) return 0;
    const float peds = luaL_optnumber(L, 1, 1);
    const float cars = luaL_optnumber(L, 2, 1);
    if (!(peds >= 0 && peds <= 1 && cars >= 0 && cars <= 1)) return 0;
    session.population_set = true;
    lua_pushboolean(L, session.pedestrians.Set(true, peds));
    lua_pushboolean(L, session.vehicles.Set(false, cars));
    return 2;
}

bool CanWalkTo(Vec from, Vec to, Vec& normal) {
    auto blocks = [&](const Matrix34& m, Bounds b) {
        if (!InsideVehicle(to, m,b) || InsideVehicle(from, m,b)) return false;
        const Vec side{m[0], 0, m[2]}, end{m[6], 0, m[8]};
        normal = std::abs((from - Position(m)).Dot(side)) >= b.width ? side : end;
        return true;
    };
    if (session.parked_car && blocks(session.personal_frame,session.personal)) return false;
    for (const auto& t : traffic) {
        if (std::abs(t.speed) <= 1.8f && blocks(t.matrix,t.bounds)) return false;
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

int SpawnPed(lua_State* L) {
    if (!Available(L) || session.spawned >= 4) return 0;
    ScanPedestrians();
    if (pedestrians.size() >= 256 || std::count_if(pedestrians.begin(),pedestrians.end(),
        [](const Traffic& p){return p.scripted;}) >= 16) return 0;
    Vec point{float(luaL_checknumber(L,1)),float(luaL_checknumber(L,2)),float(luaL_checknumber(L,3))};
    const float yaw = luaL_checknumber(L,4);
    if (!std::isfinite(yaw) || !((point-(session.foot ? Feet() : Position(session.car_frame))).Length() < 30)) return 0;
    ++session.spawned;
    if (!Ground(point,1.2f,2.5f,collider_inst.load())) return 0;
    Traffic p{0,0,0,Scale3{}.World(-yaw,point.x,point.y,point.z),0};
    p.visual = point; p.scripted = true;
    if (!++next_actor) ++next_actor;
    p.id = next_actor;
    pedestrians.push_back(p);
    lua_pushinteger(L,p.id);
    return 1;
}

int RemovePed(lua_State* L) {
    auto* t = Ped(L);
    if (!t || !t->scripted) return 0;
    pedestrians.erase(pedestrians.begin()+(t-pedestrians.data()));
    lua_pushboolean(L,true);
    return 1;
}

bool PedStep(Traffic& t, Vec velocity) {
    if (t.stepped || t.hold || session.steps >= 64) return false;
    const Vec from = Position(t.matrix), delta = velocity*dt;
    if (!(delta.Length() > .00001f && delta.Length() <= .8f)) return false;
    ++session.steps;
    t.stepped = true;
    const Vec chest = from+Vec{0,.85f,0};
    Vec hit, to = from+delta;
    if (!CanWalkTo(from,to,hit) || Ray(chest,chest+delta*(1+.22f/delta.Length()),hit)) return false;
    for (const auto& other : pedestrians) {
        if (other.id == t.id) continue;
        const auto rel = Position(other.matrix)-from;
        if (rel.Dot(delta)>0 && (rel-delta).Length()<.52f) return false;
    }
    if (!WalkableGround(to,delta)) return false;
    if (!t.scripted) {
        if (Read32(t.address+0xc8)!=t.type || Read32(t.address+0x14)!=0x46e95c || (Read32(t.address+0x148)&0x30)) return false;
        // The route controller observes the translation of the pedestrian's
        // own matrix. Leave its destination and waypoint links alone.
        std::memcpy(kernel::HostPtr(t.address+0x108),&to,sizeof(to));
    }
    t.matrix = Scale3{}.World(-std::atan2(velocity.x,-velocity.z),to.x,to.y,to.z);
    t.velocity = velocity;
    t.speed = velocity.Length();
    return true;
}

void RunPedTask(Traffic& t) {
    if (t.hold || t.stepped || t.task_time <= 0 || t.command.Length() == 0) return;
    if (!PedStep(t,t.command)) t.speed = 0;
}

int PedBlocked(lua_State* L) {
    auto* p = Ped(L);
    Vec d{float(luaL_checknumber(L,2)),0,float(luaL_checknumber(L,3))};
    if (!p || session.steps >= 64 || !(d.Length() > .01f && d.Length() <= 2)) return 0;
    ++session.steps;
    Vec pos = Position(p->matrix), hit;
    const auto chest = pos+Vec{0,.85f,0};
    lua_pushboolean(L,!CanWalkTo(pos,pos+d,hit) || Ray(chest,chest+d,hit));
    return 1;
}

int PedMove(lua_State* L) {
    auto* t = Ped(L);
    const Vec v{float(luaL_checknumber(L,2)),0,float(luaL_checknumber(L,3))};
    if (!t || !(v.Length() <= 8) || !PedStep(*t,v)) return 0;
    t->task = "move"; t->command = {}; t->task_time = dt;
    lua_pushboolean(L,true);
    return 1;
}

int PedTask(lua_State* L) {
    auto* p = Ped(L);
    static const char* const tasks[] = {"native","wait","talk","recover","walk","flee","avoid","handsup","cower",nullptr};
    const int kind = luaL_checkoption(L,2,nullptr,tasks);
    const float seconds = luaL_optnumber(L,3,0);
    const Vec v{float(luaL_optnumber(L,4,0)),0,float(luaL_optnumber(L,5,0))};
    if (!p || p->hold || !(seconds >= 0 && seconds <= 30 && v.Length() <= 8)) return 0;
    const bool moving = kind >= 4 && kind <= 6;
    if (kind && (!seconds || (moving && !v.Length()))) return 0;
    p->task = tasks[kind]; p->task_time = kind ? seconds : 0;
    p->command = moving ? v : Vec{};
    if (!kind) p->look_time = 0;
    lua_pushboolean(L,true);
    return 1;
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

void UpdateJump(bool jump, float impulse, float gravity) {
    auto& s = session;
    if (jump && s.lift == 0 && !s.crouch) s.vertical_speed = impulse;
    if (s.vertical_speed == 0 && s.lift == 0) return;
    const float dy = (s.vertical_speed - gravity * .5f * dt) * dt;
    s.vertical_speed -= gravity * dt;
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
        !(std::hypot(speed, strafe) <= 12 && std::abs(pitch) <= 1.4f &&
          (distance == 0 || (distance >= 1 && distance <= 12)))) return 0;
    moved = true;
    session.view_valid = false;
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
    auto scalar = [L](const char* name, float fallback, float lo, float hi) {
        if (!lua_istable(L, 6)) return fallback;
        lua_pushstring(L, name);
        lua_rawget(L, 6);
        const float n = lua_tonumber(L, -1);
        lua_pop(L, 1);
        return n >= lo && n <= hi ? n : fallback;
    };
    session.heading = scalar("heading", yaw, -6.283186f, 6.283186f);
    session.zoom = scalar("zoom", 1, 1, 12);
    UpdateJump(option("jump"), scalar("jump_speed", 4.8f, 1, 9), scalar("gravity", 12, 6, 30));
    auto step = (Forward(yaw, 0) * speed + Right(yaw) * strafe) * dt;
    // Integrate slide distance on the same clock as the dismount. On the exit
    // tick the rider is still at the seat; each subsequent step is swept below.
    if (session.exit_time > 0 && option("carry") && !transitioned) {
        const float elapsed = std::min(AnimationDt(),session.exit_time);
        constexpr float friction = 2.1f;
        const float decay = std::exp(-friction*elapsed);
        step = step + session.exit_velocity*((1-decay)/friction);
        session.exit_velocity = session.exit_velocity*decay;
        session.exit_time -= elapsed;
    } else if (!transitioned) session.exit_time = 0;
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
            session.exit_time = 0;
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
    lua_createtable(L, 0, 3);
    Coordinates(L, CameraPivot(yaw));
    lua_setfield(L, -2, "aim_origin");
    return 1;
}

struct Approach {
    Matrix34 frame{};
    Bounds bounds{};
    Vec point{};
    float yaw = 0, distance = 0;
    bool ready = false;
};

const char* Kind(const Entry& e) {
    return e.address ? "traffic" : "personal";
}

bool Resolve(const Entry& e, Approach& result) {
    if (e.age > 16) return false;
    if (e.address) {
        const auto* t = Find(e.address, e.type);
        if (!t || t->id != e.id || Read32(t->address + 0x13c) ||
            std::abs(t->speed) > 1.8f || (Position(t->matrix) - e.start).Length() > 1.5f) return false;
        result.frame = t->matrix;
        result.bounds = t->bounds;
    } else {
        if (!session.parked_car) return false;
        result.frame = session.personal_frame;
        result.bounds = session.personal;
    }
    const auto& m = result.frame;
    const Vec center = Position(m), delta = session.feet - center;
    if (m[4] < .7f || std::abs(delta.y) > 1.8f || delta.Length() > 9.f) return false;
    const float yaw = std::atan2(-m[6], m[8]);
    const Vec right = Right(yaw), forward = Forward(yaw, 0);
    const float side = delta.Dot(right) * e.side, along = delta.Dot(forward);
    const auto b = result.bounds;
    if (side < -.25f || InsideVehicle(session.feet, m,b) || e.lateral < b.width+.085f) return false;
    const auto door = center + right * (e.lateral * e.side) + forward * e.forward;
    // When approaching from the bumper, clear the corner before turning toward the seat.
    const bool corner = side < b.width+.09f && std::abs(along) > b.length-.01f;
    auto point = corner ? center + right * ((b.width+.30f) * e.side) + forward * std::copysign(b.length+.23f, along) : door;
    if (!Ground(point, .8f, 2.5f, collider_inst.load()) || std::abs(point.y - session.feet.y) > 1.1f) return false;
    if (e.address && InsideVehicle(point, session.personal_frame,session.personal)) return false;
    for (const auto& t : traffic) {
        if (t.address != e.address && InsideVehicle(point, t.matrix,t.bounds)) return false;
    }
    Vec hit;
    const auto chest = point + Vec{0,.85f,0};
    if (Ray(session.feet + Vec{0,.85f,0}, chest, hit) ||
        Ray(chest, door + Vec{0,.45f,0}, hit) ||
        Ray(door + Vec{0,.45f,0}, center + Vec{0,.45f,0}, hit)) return false;
    result.point = point;
    result.yaw = yaw - e.side * 1.570796327f;
    result.distance = std::hypot(point.x - session.feet.x, point.z - session.feet.z);
    result.ready = !corner && result.distance <= .24f && std::abs(point.y - session.feet.y) <= .45f;
    return true;
}

bool Select(bool personal, Approach& result, Entry& selected, bool preview = false) {
    selected = {};
    float best = 8.f;
    auto consider = [&](const Matrix34& m, const Traffic* t) {
        const Vec delta = session.feet - Position(m);
        const float d = delta.Length();
        if (d >= best) return;
        Entry e{};
        const auto b = t ? t->bounds : session.personal;
        e.lateral = b.width + (b.bike ? .35f : .26f);
        if (b.bike) e.forward = -.4f;
        e.side = delta.x*m[0] + delta.z*m[2] > 0 ? 1 : -1;
        e.start = Position(m);
        if (t) {
            e.address = t->address;
            e.type = t->type;
            e.id = t->id;
        }
        Approach a;
        if (!Resolve(e, a)) return;
        best = d;
        result = a;
        selected = e;
    };
    if (session.parked_car) consider(session.personal_frame, nullptr);
    if (!personal) for (const auto& t : traffic) consider(t.matrix, &t);
    if (selected.side == 0) return false;
    if (preview) return true;
    if (!++next_token) ++next_token;
    selected.token = next_token;
    return true;
}

bool CanEnter(lua_State* L) {
    return Available(L) && session.foot && session.lift == 0 && !transitioned;
}

int Target(lua_State* L, bool preview) {
    auto& tried = preview ? session.previewed : tried_traffic;
    if (!CanEnter(L) || tried) return 0;
    tried = true;
    Entry candidate;
    auto& e = preview ? candidate : session.target;
    Approach a;
    if (preview || lua_isnoneornil(L, 1)) {
        if (!Select(false, a, e, preview)) return 0;
    } else {
        if (!e.token || lua_tointeger(L, 1) != e.token) return 0;
        const float lateral = luaL_optnumber(L, 2, e.lateral);
        const float forward = luaL_optnumber(L, 3, e.forward);
        if (!(lateral >= .49f && lateral <= 2.5f && std::abs(forward) <= 2)) return 0;
        e.lateral = lateral;
        e.forward = forward;
        if (!Resolve(e, a)) {
            e = {};
            return 0;
        }
    }
    lua_createtable(L, 0, 9);
    Coordinates(L, a.point);
    if (!preview) {
        lua_pushinteger(L, e.token);
        lua_setfield(L, -2, "token");
    }
    Number(L,"vehicle_x",a.frame[9]);
    Number(L,"vehicle_y",a.frame[10]);
    Number(L,"vehicle_z",a.frame[11]);
    Flag(L,"bike",a.bounds.bike);
    if (e.address) {
        lua_pushinteger(L, e.id);
        lua_setfield(L, -2, "id");
    }
    lua_pushstring(L, Kind(e));
    lua_setfield(L, -2, "kind");
    Number(L, "side", e.side);
    Number(L, "yaw", a.yaw);
    Number(L, "vehicle_yaw", std::atan2(-a.frame[6], a.frame[8]));
    Number(L, "distance", a.distance);
    Flag(L, "ready", a.ready);
    return 1;
}
int EntryTarget(lua_State* L) { return Target(L,false); }
int Preview(lua_State* L) { return Target(L,true); }

int Enter(lua_State* L) {
    if (!CanEnter(L)) return 0;
    Approach a;
    if (lua_isinteger(L, 1)) {
        const auto& e = session.target;
        if (!e.token || lua_tointeger(L, 1) != e.token || e.age < .12f) return 0;
        if (!Resolve(e, a)) {
            session.target = {};
            return 0;
        }
        if (!a.ready) return 0;
    } else {
        if (tried_traffic || !(lua_isnoneornil(L, 1) || lua_isboolean(L, 1))) return 0;
        tried_traffic = true;
        if (!Select(lua_toboolean(L, 1), a,session.target)) return 0;
    }
    const auto e = session.target;
    const char* kind = Kind(e);
    session.target = {};
    session.ambient = e.address;
    session.ambient_id = e.id;
    session.exit_time = 0;
    session.model = e.type;
    session.car_frame = a.frame;
    for (auto& s : session.stops) if (s.address == e.address) s = {};
    session.foot = false;
    session.tracking_speed = false;
    session.driving_profile = false;
    session.yaw = std::atan2(-a.frame[6],a.frame[8]);
    session.crouch = session.look_back = false;
    session.camera_log = 0;
    camera_passes = 0;
    session.parked_car = e.address != 0;
    PublishDriveKind(DrivingProfile());
    transitioned = true;
    cheats::PlaceModVehicle(*tl_guest_ctx, tl_guest_base, session.car, session.instance,
                            session.car_frame.data(), e.address != 0);
    lua_pushstring(L, kind);
    return 1;
}

int Exit(lua_State* L) {
    if (!Available(L) || session.foot || transitioned || tried_exit) return 0;
    tried_exit = true;
    const auto m = session.car_frame;
    Vec dest;
    const auto sim = session.car ? Read32(session.car + 8) : 0;
    bool wheel_ground = false, airborne = true;
    if (CanAccess(sim, 0x184) && vehicle::ReadAirborne(sim, airborne) && !airborne && m[4] >= .72f)
        wheel_ground = true;
    const auto collider = sim ? Read32(sim + 0x68) : 0;
    float clearance = collider ? cheats::ReadVehInstRestClearance(sim, collider) : 0;
    if (!(clearance >= 0 && clearance <= 2)) clearance = 0;
    const float fallback_y = m[10]-clearance;
    auto* vehicle = Find(session.ambient,session.model);
    const Bounds b = vehicle ? vehicle->bounds : session.personal;
    bool bail = false;
    if (lua_istable(L,1)) {
        lua_pushliteral(L,"bail");
        lua_rawget(L,1);
        bail = lua_isboolean(L,-1) && lua_toboolean(L,-1);
        lua_pop(L,1);
    }
    if (!BesideVehicle(m, session.ambient, dest, wheel_ground, fallback_y,b,bail)) return 0;
    auto parked = m;
    session.exit_time = 0;
    if (bail) {
        auto v = LinearVelocity(Read32(collider+0x10));
        v.y = 0;
        const float speed = v.Length();
        if (speed > 0 && speed < 200) {
            session.exit_velocity = v*std::min(1.f,70.f/speed);
            session.exit_time = .75f;
        }
        // An abandoned motorcycle must not remain suspended on one wheel.
        auto road = Position(m);
        if (b.bike && Ground(road,.8f,6.f,collider_inst.load()))
            parked = Scale3{}.World(std::atan2(m[6],m[8]),road.x,road.y+clearance,road.z);
    }
    session.feet = dest;
    session.yaw = std::atan2(-m[6], m[8]);
    session.pitch = -.12f;
    session.foot = true;
    session.driving_profile = false;
    PublishDriveKind(nullptr);
    session.wheel_ground = false;
    session.parked_car = true;
    transitioned = true;
    if (auto* t = Find(session.ambient, session.model)) {
        t->matrix = parked;
        t->speed = 0;
        cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, t->address, parked.data(), 0, dt);
    } else {
        session.personal_frame = parked;
    }
    lua_pushboolean(L, true);
    lua_createtable(L,0,6);
    Coordinates(L,dest);
    Number(L,"side",(dest-Position(m)).Dot(Right(session.yaw)));
    Number(L,"forward",(dest-Position(m)).Dot(Forward(session.yaw,0)));
    Number(L,"yaw",session.yaw);
    Flag(L,"carry",session.exit_time > 0);
    Number(L,"vehicle_x",m[9]-m[3]*clearance); Number(L,"vehicle_y",m[10]-m[4]*clearance);
    Number(L,"vehicle_z",m[11]-m[5]*clearance);
    Number(L,"vehicle_pitch",std::asin(std::clamp(-m[7],-1.f,1.f)));
    Number(L,"vehicle_roll",std::atan2(-m[1],m[4]));
    return 2;
}

// Correct the grounded longitudinal response without replacing the wheel solver,
// vertical momentum, or an impact impulse delivered since the last tick.
int Handling(lua_State* L) {
    if (!Available(L) || session.foot || transitioned || adjusted || DrivingProfile()) return 0;
    const float top = luaL_checknumber(L, 1) / 3.6f;
    const float acceleration = luaL_checknumber(L, 2), brake = luaL_checknumber(L, 3);
    const float drag = luaL_checknumber(L, 4), grip = luaL_checknumber(L, 5);
    const float loss = luaL_checknumber(L, 6);
    if (!(top >= 5 && top <= 140 && acceleration > 0 && acceleration <= 60 &&
          brake > 0 && brake <= 40 && drag >= 0 && drag <= .02f &&
          grip > 0 && grip <= 3 && loss > 0 && loss <= 1)) return 0;
    adjusted = true;
    const auto sim = Read32(session.car + 8);
    const auto collider = Read32(sim + 0x68), ics = Read32(collider + 0x10);
    bool airborne;
    if (!CanAccess(ics, 0x8c) || !vehicle::ReadAirborne(sim, airborne) || airborne ||
        session.car_frame[4] < .65f) {
        session.tracking_speed = false;
        return 0;
    }
    const float mass = ReadF32(ics + 4);
    const Vec v{ReadF32(ics + 0x44), ReadF32(ics + 0x48), ReadF32(ics + 0x4c)};
    const auto forward = Forward(session.yaw, 0), right = Right(session.yaw);
    const float speed = v.Dot(forward), slip = v.Dot(right);
    const float gas = ReadF32(sim + 0x70), pedal = ReadF32(sim + 0x74), hand = ReadF32(sim + 0x78);
    if (!(mass > 1 && mass < 100000 && v.Length() < 200 && std::abs(gas) <= 1.01f &&
          std::abs(pedal) <= 1.01f && std::abs(hand) <= 1.01f)) {
        session.tracking_speed = false;
        return 0;
    }
    const float last = session.previous_speed;
    session.previous_speed = speed;
    if (!session.tracking_speed || std::abs(speed - last) > 35.f * dt + .4f) {
        session.tracking_speed = true;
        return 0;
    }
    const float traction = grip * (hand > .1f || std::abs(slip) > 2 ? loss : 1.f);
    const float limit = 9.81f * traction;
    float change = 0;
    if (last > .2f || (gas > .01f && last >= 0)) {
        const float drive = std::min(limit, acceleration * std::max(0.f, gas));
        const float stop = std::min(limit, brake * std::max({0.f, pedal, hand}));
        const float target = std::clamp(last + (drive - stop - drag*last*last - .22f) * dt, 0.f, top);
        // Keep native deceleration from walls, slopes and hard braking.
        change = std::clamp(target - speed, -12.f * dt, speed < last - dt ? 0.f : limit * dt);
    }
    const float lateral = std::clamp(-slip * traction * 2 * dt, -limit * dt, limit * dt);
    const Vec next = v + forward * change + right * lateral;
    auto write = [](uint32_t addr, float value) { std::memcpy(kernel::HostPtr(addr), &value, sizeof(value)); };
    write(ics + 0x44, next.x);
    write(ics + 0x4c, next.z);
    write(ics + 0x2c, mass * next.x);
    write(ics + 0x34, mass * next.z);
    session.previous_speed = speed + change;
    lua_pushboolean(L, true);
    return 1;
}

void WakeTrafficBody(uint32_t collider) {
    if (!session.ambient || !tl_guest_ctx || !tl_guest_base || !CanAccess(collider, 0x68)) return;
    if (!controls.gas && !controls.brake && controls.throttle <= 0 && controls.brake_pressure <= 0 &&
        LinearVelocity(Read32(collider + 0x10)).Length() < .05f) return;
    const auto level = Read32(0x005580f0), states = Read32(level + 0x20);
    const auto index = safe_mem::Read16(session.instance + 8, 0xffff);
    const auto state = !level || !states || index == 0xffff ? 0 : safe_mem::Read8(states + index);
    const bool inactive = state == 2 || state == 3;
    auto sleep = Read32(collider + 0x64);
    if (!inactive && Read32(sleep + 4) != 2) return;

    auto& ctx = *tl_guest_ctx;
    const X86Context saved = ctx;
    const uint32_t scratch = (saved.esp - 128u) & ~0xfu;
    if (scratch < 0x10000u || !CanAccess(scratch - 256u, 384u)) return;
    if (inactive) {
        // Velocity writes cannot move a body outside phLevel's active list.
        ctx.esp = scratch - 16;
        kernel::W32(ctx.esp, 0);
        kernel::W32(ctx.esp + 4, index);
        kernel::W32(ctx.esp + 8, collider);
        kernel::W32(ctx.esp + 12, 0);
        ctx.ecx = level;
        sub_002A73C0(ctx, tl_guest_base);
    }
    sleep = Read32(collider + 0x64);
    const auto ics = Read32(sleep + 8);
    if (CanAccess(sleep, 0x60) && Read32(sleep + 4) == 2 && (!ics || CanAccess(ics + 0x5c, 48))) {
        ctx.esp = scratch - 4;
        kernel::W32(ctx.esp, 0);
        ctx.ecx = sleep;
        sub_002A2B30(ctx, tl_guest_base);
    }
    ctx = saved;
}

// Apply the selected car's longitudinal response once per Cruise tick. Native
// suspension, road contact and collision impulses still come from the live body.
void Drive(const DriveProfile& p) {
    const auto sim = Read32(session.car+8);
    const auto collider = Read32(sim+0x68), ics = Read32(collider+0x10);
    WakeTrafficBody(collider);
    bool airborne;
    if (!CanAccess(ics,0x8c) || !vehicle::ReadAirborne(sim,airborne) || airborne || session.car_frame[4] < .65f) {
        session.driving_profile = false;
        return;
    }
    const float mass = ReadF32(ics+4);
    const auto v = LinearVelocity(ics);
    if (!(mass > 1 && mass < 100000 && v.Length() < 200 && std::abs(controls.steer) <= 1.01f)) {
        session.driving_profile = false;
        return;
    }
    const auto forward = Forward(session.yaw,0), right = Right(session.yaw);
    const float measured = v.Dot(forward), slip = v.Dot(right);
    float speed = session.driving_profile ? session.drive_speed : measured;
    // A sudden loss of speed, e.g. striking a wall, must not be undone on the next frame.
    if (std::abs(measured-speed) > 35*dt+.4f || std::abs(measured)+12*dt < std::abs(speed)) speed = measured;
    const float top = p.top/3.6f, reverse = std::min(top*.28f,12.f);
    const float grip = p.grip*(controls.handbrake || std::abs(slip)>2 ? p.loss : 1.f);
    const float traction = 9.81f*grip;
    const float gas = controls.throttle > 0 ? controls.throttle : float(controls.gas);
    const float brake = controls.brake_pressure > 0 ? controls.brake_pressure : float(controls.brake);
    const float pedal = (gas > 0) - (brake > 0);
    const bool braking = speed*pedal < 0 || controls.handbrake || (gas && brake);
    const float resistance = p.drag*speed*speed+.22f;
    if (braking || !pedal) {
        const float force = controls.handbrake ? 1.f : std::max(gas,brake);
        const float decel = braking ? std::min(p.brake*force,1.5f*traction) : 0;
        speed -= std::copysign(std::min(std::abs(speed),(decel+resistance)*dt),speed);
    } else {
        const float thrust = std::min(traction,p.accel*(pedal>0 ? gas : brake*.5f));
        const float delta = (thrust-resistance)*dt;
        speed = pedal*std::max(0.f,std::abs(speed)+delta);
    }
    speed = std::clamp(speed,-reverse,top);
    const float lateral = slip-std::clamp(slip*(1-std::exp(-grip*8*dt)),-traction*dt,traction*dt);
    const Vec next = forward*speed + right*lateral;
    auto write = [](uint32_t addr, float value) { std::memcpy(kernel::HostPtr(addr),&value,sizeof(value)); };
    write(ics+0x44,next.x); write(ics+0x4c,next.z);
    write(ics+0x2c,mass*next.x); write(ics+0x34,mass*next.z);
    write(sim+0xb0,speed);
    session.drive_speed = speed;
    session.driving_profile = true;

    const float steer = std::clamp(controls.steer,-1.f,1.f)*p.steering*(3.14159265f/180);
    const float rate = -speed*std::tan(steer)/p.wheelbase;
    const float max_rate = std::min(1.8f,traction/std::max(1.f,std::abs(speed)));
    drive_turn = {ics, std::clamp(rate,-max_rate,max_rate), !PersonalBounds(p.type).bike && Read32(sim+0x18)==2};
}

void LimitTrafficSpeed(const Traffic& car) {
    if (!car.profile || !car.profile->traffic_speed || car.crashing || car.address==session.ambient ||
        car.speed <= car.profile->traffic_speed/3.6f || Read32(car.address+0x138)!=car.type ||
        safe_mem::Read16(car.address+0x2c)!=car.slot || Read32(car.address+0x13c)) return;
    const float current = ReadF32(car.address+0xe0);
    if (current != car.speed) return;
    const float limited = std::max(car.profile->traffic_speed/3.6f,current-car.profile->brake*dt);
    std::memcpy(kernel::HostPtr(car.address+0xe0), &limited, sizeof(limited));
}

// Intersect a ray with a traffic car's oriented body, in the car's local axes.
float Intersect(const Traffic& car, Vec from, Vec dir, float limit, float radius) {
    const auto& m = car.matrix;
    const Vec delta = from - Position(m);
    float lo = 0, hi = limit;
    const float half[] = {car.bounds.width-.14f + radius, .78f + radius, car.bounds.length-.17f + radius};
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

int GroundY(lua_State* L) {
    Vec point{float(luaL_checknumber(L, 1)), float(luaL_checknumber(L, 2)), float(luaL_checknumber(L, 3))};
    const float above = luaL_checknumber(L, 4), below = luaL_checknumber(L, 5);
    if (!Available(L) || !session.foot || casts >= 16 || !((point - Feet()).Length() <= 100 &&
        above >= 0 && below >= 0 && above + below > 0 && above + below <= 30)) return 0;
    ++casts;
    if (!Ground(point, above, below, collider_inst.load())) return 0;
    lua_pushnumber(L, point.y);
    return 1;
}

int Trace(lua_State* L) {
    const float yaw = luaL_checknumber(L, 1), pitch = luaL_checknumber(L, 2);
    const float range = luaL_checknumber(L, 3), radius = luaL_optnumber(L, 4, 0);
    if (!Available(L) || !session.foot) return 0;
    last_hit = 0;
    if (casts >= 16 || !std::isfinite(yaw) ||
        !(std::abs(pitch) <= 1.6f && range > 0 && range <= 500 && radius >= 0 && radius <= 3)) return 0;
    ++casts;
    Vec start = Feet() + Vec{0,EyeHeight(),0} + Right(yaw) * .2f;
    if (!lua_isnoneornil(L, 5)) {
        start = {float(luaL_checknumber(L, 5)), float(luaL_checknumber(L, 6)), float(luaL_checknumber(L, 7))};
        if (!((start - Feet()).Length() <= 100)) return 0;
    }
    const auto dir = Forward(yaw, pitch);
    Vec hit;
    const bool wall = Ray(start, start + dir * range, hit);
    float distance = wall ? std::min(range, (hit - start).Length()) : range;
    Traffic personal{0,0,0,session.personal_frame,0};
    personal.bounds = session.personal;
    const float own = Intersect(personal, start, dir, distance, 0);
    const bool parked = own < distance;
    distance = own;
    const Traffic* target = nullptr;
    for (const auto& t : traffic) {
        const auto d = Intersect(t, start, dir, distance, radius);
        if (d < distance) {
            distance = d;
            last_hit = t.address;
            target = &t;
        }
    }
    lua_createtable(L, 0, 7);
    Coordinates(L, start + dir * distance);
    Number(L, "distance", distance);
    Flag(L, "hit", wall || parked || last_hit);
    Flag(L, "vehicle", parked || last_hit);
    if (target) {
        lua_createtable(L, 0, 3);
        Coordinates(L, Position(target->matrix) + Vec{0,.44f,0});
        lua_pushinteger(L, target->id);
        lua_setfield(L, -2, "id");
        lua_setfield(L, -2, "target");
    }
    return 1;
}

bool HoldTraffic(const Traffic& t, float seconds) {
    if (t.address == session.ambient || Read32(t.address + 0x13c)) return false;
    Stop* slot = nullptr;
    for (auto& s : session.stops) {
        if (s.address == t.address) { slot = &s; break; }
        if (!s.address) slot = &s;
    }
    if (!slot) return false;
    *slot = {t.address, t.type, t.id, std::max(seconds, slot->seconds)};
    cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, t.address, t.matrix.data(), 0, dt);
    return true;
}

int HoldCar(lua_State* L) {
    if (!Available(L)) return 0;
    const auto* t = Actor(luaL_checkinteger(L,1),traffic);
    const float seconds = luaL_checknumber(L,2);
    if (!t || t->address == session.ambient || !(seconds >= 0 && seconds <= 30)) return 0;
    if (!seconds) {
        for (auto& stop : session.stops) if (stop.address == t->address) stop = {};
    } else if (!HoldTraffic(*t,seconds)) return 0;
    lua_pushboolean(L,true);
    return 1;
}

int StopTraffic(lua_State* L) {
    const float seconds = luaL_checknumber(L, 1);
    if (!Available(L) || !session.foot || !last_hit || !(seconds > 0 && seconds <= 30)) return 0;
    for (const auto& t : traffic) {
        if (t.address != last_hit || !HoldTraffic(t, seconds)) continue;
        last_hit = 0;
        lua_pushboolean(L, true);
        return 1;
    }
    return 0;
}

int StopTrafficNear(lua_State* L) {
    const Vec origin{float(luaL_checknumber(L, 1)), float(luaL_checknumber(L, 2)), float(luaL_checknumber(L, 3))};
    const float radius = luaL_checknumber(L, 4), seconds = luaL_checknumber(L, 5);
    if (!Available(L) || !session.foot || casts >= 16 ||
        !((origin - Feet()).Length() <= 100 && radius > 0 && radius <= 12 && seconds > 0 && seconds <= 30)) return 0;
    ++casts;
    int count = 0;
    for (const auto& t : traffic) {
        if (casts >= 16 || count == int(session.stops.size())) break;
        const Vec center = Position(t.matrix) + Vec{0,.44f,0};
        const float distance = (center - origin).Length();
        if (distance > radius) continue;
        Vec hit;
        ++casts;
        if (distance > .01f && Ray(origin, center, hit) && (hit - origin).Length() < distance - .05f) continue;
        if (HoldTraffic(t, seconds)) ++count;
    }
    lua_pushinteger(L, count);
    return 1;
}

const Matrix34& ViewFrame() {
    if (session.view_valid) return session.view;
    const float yaw = session.yaw + (session.look_back ? 3.14159265f : 0.f), pitch = session.pitch;
    auto right = Right(yaw), back = Forward(yaw, pitch) * -1;
    const Vec up{-std::sin(yaw)*std::sin(pitch), std::cos(pitch), std::cos(yaw)*std::sin(pitch)};
    auto pivot = CameraPivot(yaw);
    auto pos = pivot + back * session.distance;
    Vec hit;
    if (session.distance && Ray(pivot, pos, hit)) pos = pivot + back * std::max(.12f, (hit - pivot).Length() - .15f);
    session.view = {right.x,right.y,right.z, up.x,up.y,up.z, back.x,back.y,back.z, pos.x,pos.y,pos.z};
    session.view_valid = true;
    return session.view;
}

int WorldToScreen(lua_State* L) {
    if (!Available(L) || !session.foot || session.projections >= 128) return 0;
    ++session.projections;
    Vec v{float(luaL_checknumber(L,1)),float(luaL_checknumber(L,2)),float(luaL_checknumber(L,3))};
    const auto& view = ViewFrame();
    const Vec delta = v-Position(view);
    auto axis = [&](int k) { return delta.Dot({view[k],view[k+1],view[k+2]}); };
    float x,y;
    const float depth = -axis(6);
    if (!media::Project(axis(0),axis(3),depth,session.zoom,x,y)) return 0;
    lua_createtable(L,0,3);
    Number(L,"x",x); Number(L,"y",y); Number(L,"depth",depth);
    return 1;
}

void UpdateCamera() {
    const auto& view = ViewFrame();
    std::lock_guard lock(camera_mu);
    camera = view;
    // Map and camera getters return guest pointers which can both be live in one frame.
    if (!camera_va) camera_va = mem::AllocSystem(2 * sizeof(Matrix34));
    if (camera_va) {
        const auto feet = Feet();
        const auto map = Scale3{}.World(-(moved ? session.heading : session.yaw), feet.x, feet.y, feet.z);
        std::memcpy(kernel::HostPtr(camera_va), camera.data(), sizeof(camera));
        std::memcpy(kernel::HostPtr(camera_va + sizeof(Matrix34)), map.data(), sizeof(map));
    }
}

}  // namespace

void Register(lua_State* L, const std::string& folder, const std::string& dir) {
    static const luaL_Reg bindings[] = {
        {"cruise",State}, {"move",Move}, {"entry_target",EntryTarget}, {"enter",Enter}, {"exit",Exit},
        {"world_to_screen",WorldToScreen}, {"personal_rider",Rider},
        {"entry_preview",Preview}, {"vehicle_bounds",VehicleBounds}, {"vehicle_profile",VehicleProfile},
        {"hold_pedestrian",HoldPedestrian}, {"pedestrian_task",PedTask}, {"pedestrian_state",PedState},
        {"pedestrian_blocked",PedBlocked}, {"pedestrian_path",PedPath}, {"pedestrian_move",PedMove}, {"pedestrian_event",PedEvent},
        {"pedestrian_look_at",PedLook}, {"spawn_pedestrian",SpawnPed}, {"remove_pedestrian",RemovePed},
        {"handling",Handling}, {"set_population",SetPopulation},
        {"traffic",Cars}, {"pedestrians",People}, {"replace_actor",Replace},
        {"hold_traffic",HoldCar}, {"engine_sound",Engine},
        {"ground_y",GroundY}, {"trace",Trace}, {"stop_traffic",StopTraffic}, {"stop_traffic_near",StopTrafficNear},
        {nullptr,nullptr}
    };
    lua_newtable(L);
    lua_pushlstring(L, folder.data(), folder.size());
    lua_pushlstring(L, dir.data(), dir.size());
    luaL_setfuncs(L, bindings, 2);
    lua_setfield(L, -2, "player");
}

float CameraZoom() { return camera_zoom.load(std::memory_order_relaxed); }

void BeginTick() {
    drive_turn = {};
    session.steps = session.events = session.inspections = session.spawned = 0;
    session.previewed = session.view_valid = false;
    session.scanned_peds = session.own_engine = false;
    session.engine_cars = {};
    session.queries = session.ground_alignments = session.projections = 0;
    ticking = true;
    claimed = moved = transitioned = adjusted = false;
    started = tried_start = tried_traffic = tried_exit = false;
    session.population_set = false;
    turn = tilt = 0;
    last_hit = casts = 0;
    const auto& tel = Telemetry();
    paused = tel.in_game_pause || tel.in_city_map || tel.in_save_screen || g_focus_paused;
    if (session.car && static_cast<UiContext>(tel.ui_context.load()) == UiContext::MainMenu) {
        const uint32_t mgr = Read32(0x00557ed0);
        const uint32_t state = mgr ? Read32(mgr + 4) : 0;
        paused = paused || state == 2 || state == 3;
    }
#ifndef MC3DR_MOD_HOST_TEST
    paused = paused || app::MenuOpen();
#endif
    if (paused && session.car) {
        session.swept_car = false;
        session.tracking_feet = false;
        const uint32_t city = Read32(0x00533e24);
        if (!city || Read32(city + 4) != session.event || Read32(session.event + 0x10) != 1 ||
            Read32(0x0053f2d4) != 2 || Opt().online_mode || cheats::IsOnlineCruiseActive() ||
            online::IsInOnlineRaceSession() || cheats::IsNativeReplayPlaybackActive()) Release();
    }
    if (!paused) {
        previous_peds.swap(pedestrians);
        pedestrians.clear();
    }
    dt = ReadF32(0x004b2d48);
    if (!(dt > 0 && dt <= .25f)) dt = 1.f / 60;
    dt = std::min(dt, .1f);
    std::lock_guard lock(input_mu);
    controls = latest;
}

void EndTick() {
    ticking = false;
    camera_zoom = claimed && moved && session.foot ? session.zoom : 1;
    custom_engine = claimed && session.own_engine && !session.foot ? Read32(session.car+0x10) : 0;
    for (size_t i = 0; i < traffic_engines.size(); ++i)
        traffic_engines[i] = claimed ? session.engine_cars[i] : 0;
    if (!claimed) {
        driving_kind = -1;
        if (paused && session.car) media::KeepPausedFrame(session.dir);
        if (!paused && session.car) Release();
        return;
    }
    auto& s = session;
    s.swept_car = !s.foot && !transitioned;
    if (!s.scanned_peds && (held_count || !previous_peds.empty())) ScanPedestrians();
    unsigned count = 0;
    for (const auto& ped : pedestrians) if (!ped.scripted && (ped.hold > 0 || ped.task_time > 0))
        held_peds[count++] = (uint64_t(ped.type) << 32) | ped.address;
    held_count = count;
    const auto p = s.feet;
    if (s.foot) {
        if (!moved && !transitioned) s.exit_time = 0;
        UpdateCamera();
        cheats::PlaceModVehicle(*tl_guest_ctx, tl_guest_base, s.car, s.instance, s.personal_frame.data(), false);
    }
    if (!adjusted) s.tracking_speed = false;
    const auto* profile = DrivingProfile();
    PublishDriveKind(profile);
    if (profile && !transitioned) Drive(*profile);
    else s.driving_profile = false;
    for (const auto& car : traffic) LimitTrafficSpeed(car);
    if (s.ambient) {
        if (!s.foot) {
            const float speed = s.driving_profile ? s.drive_speed : Telemetry().speed_kmh.load() / 3.6f;
            cheats::SyncModTraffic(*tl_guest_ctx, tl_guest_base, s.ambient, s.car_frame.data(),
                                    std::isfinite(speed) ? speed : 0, dt);
        } else if (auto* t = Find(s.ambient, s.model); !t || (Position(t->matrix) - p).Length() > 55) {
            s.ambient = s.ambient_id = 0;
        }
    }
    for (size_t i = 0; i < stopped.size(); ++i) stopped[i] = s.stops[i].address;
    occupied = s.ambient;
    {
        std::lock_guard lock(parking_mu);
        parked_id = !s.foot && s.parked_car ? s.car : 0;
        parked_frame = s.personal_frame;
        hidden = parked_id;
    }
    mute_radio = s.foot && s.mute_radio;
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
bool ReplacingTrafficEngine(uint32_t ambient) {
    if (!ambient) return false;
    if (custom_engine.load() && occupied.load() == ambient) return true;
    for (const auto& a : traffic_engines) if (a.load() == ambient) return true;
    return false;
}
bool ReplacingEngine(uint32_t sound) {
    const auto audio = custom_engine.load();
    return audio && sound && (Read32(audio+0x50)==sound || Read32(audio+0x54)==sound || Read32(audio+0x58)==sound);
}
bool OnFoot() { return foot.load(); }
bool DrivingBike(bool native_bike) {
    const auto kind = driving_kind.load(std::memory_order_relaxed);
    return kind < 0 ? native_bike : kind == 1;
}
bool DrivingProfiledCar() { return driving_kind.load(std::memory_order_relaxed)==0; }
bool HasDriveRotation(uint32_t ics) { return ics && ics == drive_turn.ics; }

bool AdjustDriveRotation(uint32_t ics, float seconds, float delta[3]) {
    if (!HasDriveRotation(ics) || !(seconds>0 && seconds<=.25f) ||
        Opt().online_mode || cheats::IsOnlineCruiseActive() || online::IsInOnlineRaceSession() ||
        cheats::IsNativeReplayPlaybackActive()) return false;
    // Substitute only the integrated angular velocity. The alternate integrator
    // can also add a separate collision correction to this vector.
    const float yaw = ReadF32(ics+0x54);
    if (!(std::abs(yaw)<4)) return false;
    delta[1] += (drive_turn.yaw_rate-yaw)*seconds;
    if (drive_turn.stabilize) {
        const float ax = ReadF32(ics+0x50), az = ReadF32(ics+0x58);
        const float bx = ReadF32(ics+0x74), bz = ReadF32(ics+0x7c);
        const float right_y = ReadF32(ics+0x60);
        if (std::abs(ax)<5 && std::abs(az)<5 && std::abs(bx)<=1 && std::abs(bz)<=1 && std::abs(right_y)<=1) {
            // Cancel motorcycle banking around the longitudinal axis. Keep
            // suspension pitch so the replacement still follows road grades.
            const float roll = (ax*bx+az*bz)*seconds + right_y*(1-std::exp(-10*seconds));
            delta[0] -= bx*roll;
            delta[2] -= bz*roll;
        }
    }
    return true;
}
bool PausedView() {
    if (!OnFoot() || g_focus_paused || Opt().online_mode || cheats::IsNativeReplayPlaybackActive()) return false;
    const auto& t = Telemetry();
    if (t.in_city_map || t.in_save_screen || t.race_intro || t.race_countdown) return false;
    const auto ui = static_cast<UiContext>(t.ui_context.load());
    if (ui == UiContext::Gameplay) return t.in_game_pause.load();
    if (ui != UiContext::MainMenu) return false;
    // in_game_pause only covers pages where the native pause camera accepts input.
    const auto app = Read32(0x00557ed0);
    return t.in_game_pause || (app && Read32(app + 4) == 2 && Read32(0x0053f2d4) == 2);
}
bool RadioMuted() { return mute_radio.load(std::memory_order_relaxed); }
uint32_t MapFrame(uint32_t player, uint32_t original) {
    if (!OnFoot() || Opt().online_mode || cheats::IsNativeReplayPlaybackActive()) return original;
    const auto mgr = Read32(0x00558814);
    if (!player || !mgr || player != Read32(mgr + 8) || original != local_inst.load() + 0x10)
        return original;
    std::lock_guard lock(camera_mu);
    return camera_va ? camera_va + sizeof(Matrix34) : original;
}
bool HideVehicle(uint32_t car) { return car && car == hidden.load(); }
bool ParkedFrame(uint32_t car, float* matrix) {
    std::lock_guard lock(parking_mu);
    if (!car || parked_id != car) return false;
    std::copy(parked_frame.begin(), parked_frame.end(), matrix);
    return true;
}
bool Camera(float* matrix) {
    if (!OnFoot()) return false;
    std::lock_guard lock(camera_mu);
    std::copy(camera.begin(), camera.end(), matrix);
    return true;
}
uint32_t CameraForView(uint32_t manager, uint32_t view) {
    if (!OnFoot() || g_focus_paused || Opt().online_mode || cheats::IsNativeReplayPlaybackActive()) return 0;
    const auto& tel = Telemetry();
    const bool pause_view = PausedView();
    if (!pause_view && (tel.in_city_map || tel.in_save_screen || tel.race_intro || tel.race_countdown ||
        static_cast<UiContext>(tel.ui_context.load()) != UiContext::Gameplay)) return 0;
    const auto players = Read32(0x00558814);
    const auto local = players ? Read32(players + 8) : 0;
    const auto mgr = local ? Read32(local + 0x54) : 0;
    if ((!manager && !view) || !mgr || (!pause_view && safe_mem::Read8(mgr + 0x68)) || (manager && manager != mgr) ||
        (view && view != Read32(mgr + 0x0c))) return 0;
    std::lock_guard lock(camera_mu);
    if (camera_va) camera_passes.fetch_or(manager ? 1u : 2u);
    return camera_va;
}
bool HeldPedestrian(uint32_t address) {
    const auto count = held_count.load();
    for (unsigned i=0; i<count; ++i) {
        const auto key = held_peds[i].load();
        if (uint32_t(key) == address)
            return Read32(address+0xc8) == (key >> 32) && !(Read32(address+0x148) & 0x30);
    }
    return false;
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

// Only map, ambient search and pedestrian interest queries follow the
// on-foot player. In particular, collision and driving still use the car.
extern "C" void __imp__sub_002C84D0(X86Context& ctx, uint8_t* base);
extern "C" void sub_002C84D0(X86Context& ctx, uint8_t* base) {
    const auto player = ctx.ecx;
    const auto caller = game::safe_mem::Read32(ctx.esp);
    __imp__sub_002C84D0(ctx, base);
    if (game::aspect_fix::ScopedCityMapDraw::Active() ||
        caller == 0x6b026 || caller == 0x6b0ea || caller == 0x225f68 ||
        caller == 0x226913 || caller == 0x2269a5 || caller == 0x226fb0 ||
        caller == 0x1ecc9 || caller == 0x1ecd4 || caller == 0x1f3c2 || caller == 0x1f3cd)
        ctx.eax = game::mods::player::MapFrame(player, ctx.eax);
}

// mcPlayer::Update also submits the camera and the car directly to the
// ambient manager. The second vector points at the instance translation.
extern "C" void __imp__sub_0006EE30(X86Context& ctx, uint8_t* base);
extern "C" void sub_0006EE30(X86Context& ctx, uint8_t* base) {
    using game::safe_mem::Read32;
    if (game::mods::player::OnFoot()) {
        const auto caller = Read32(ctx.esp);
        const auto position = Read32(ctx.esp+8);
        if ((caller == 0x2c17fb || caller == 0x2c04f9) && position >= 0x24) {
            const auto local = Read32(Read32(0x558814)+8);
            const auto frame = game::mods::player::MapFrame(local, position-0x24);
            if (frame != position-0x24) {
                kernel::W32(ctx.esp+8, frame+0x24);
                kernel::W32(ctx.esp+4, frame-sizeof(game::mods::Matrix34)+0x24);
            }
        }
    }
    __imp__sub_0006EE30(ctx, base);
}
