#include "game/mod_media.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <vector>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

#ifndef MC3DR_MOD_HOST_TEST
#include "common/aspect.h"
#endif
#include "common/options.h"
#include "game/mod_log.h"
#include "game/mod_lua_bindings.h"
#include "game/mod_player.h"
#include "game/touch_context.h"
#include "gpu/state.h"
#include "gpu/texture.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

namespace d3d {
bool SubmitModTriangles(gpu::State&, const void*, uint32_t, const uint16_t*, uint32_t);
gpu::State& State();
}

namespace game::mods::media {
namespace {

namespace fs = std::filesystem;
constexpr size_t kMaxModelBytes = 112u << 20;
constexpr size_t kMaxTextureBytes = 20u << 20;
constexpr size_t kMaxCarTextureBytes = 16u << 20;
std::atomic<size_t> car_texture_bytes{0};
constexpr size_t kMaxSampleBytes = 48u << 20;
constexpr size_t kMaxDraws = 32;
constexpr size_t kMaxReplacements = 128 + 256 + 1;
constexpr size_t kMaxAttachments = 130;
size_t replacements = 0, attachments = 0;

struct UV { float u, v; };
struct Point { int16_t x, y, z; };
struct Vertex { float x, y, z; uint32_t color; UV uv; };
static_assert(sizeof(Vertex) == 24 && sizeof(Point) == 6);

}  // namespace

struct Texture {
    std::vector<uint32_t> pixels;
    uint32_t side = 0;
    uint32_t texture = 0, data = 0;
    size_t car_bytes = 0;

    bool Upload() {
#ifdef MC3DR_MOD_HOST_TEST
        texture = 1;
#else
        if (texture) return true;
        const auto bytes = side * side * 4u;
        data = mem::AllocContiguous(bytes, 0, 0xffffffffu, 0x1000);
        if (!data) return false;
        texture = mem::AllocSystem(20);
        if (!texture) {
            mem::FreeContiguous(data);
            data = 0;
            return false;
        }
        const uint32_t log = std::countr_zero(side);
        kernel::W32(texture, 0x40001);
        kernel::W32(texture + 4, mem::PhysicalFromVirtual(data));
        kernel::W32(texture + 8, 0);
        kernel::W32(texture + 12, 0x10621 | (log << 20) | (log << 24));
        kernel::W32(texture + 16, 0);
        // Xbox A8R8G8B8 addresses interleave the column and row bits.
        std::array<uint32_t, 1024> spread{};
        for (uint32_t i = 1; i < side; ++i) spread[i] = (spread[i >> 1] << 2) | (i & 1);
        auto* dst = static_cast<uint32_t*>(kernel::HostPtr(data));
        for (uint32_t y = 0; y < side; ++y)
            for (uint32_t x = 0; x < side; ++x)
                dst[spread[x] | (spread[y] << 1)] = pixels[y * side + x];
        gpu::MarkDirty(texture);
        std::vector<uint32_t>().swap(pixels);
#endif
        return true;
    }

    ~Texture() {
        if (car_bytes) car_texture_bytes.fetch_sub(car_bytes, std::memory_order_relaxed);
#ifndef MC3DR_MOD_HOST_TEST
        if (mem::Base()) {
            if (texture) mem::FreeSystem(texture);
            if (data) mem::FreeContiguous(data);
        }
#endif
    }
};

std::shared_ptr<Texture> LoadCarTexture(const std::filesystem::path& path) {
    std::error_code ec;
    if (path.extension() != ".bgra" || fs::is_symlink(path, ec) || !fs::is_regular_file(path, ec)) return {};
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    for (uint32_t side = 1; side <= 1024; side *= 2) {
        const size_t bytes = side * side * 4;
        if (length != std::streamoff(bytes)) continue;
        auto texture = std::make_shared<Texture>();
        texture->car_bytes = bytes;
        if (car_texture_bytes.fetch_add(bytes, std::memory_order_relaxed) > kMaxCarTextureBytes - bytes) return {};
        texture->side = side;
        texture->pixels.resize(side * side);
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(texture->pixels.data()), bytes)) return {};
        return texture;
    }
    return {};
}

uint32_t UploadTexture(const std::shared_ptr<Texture>& texture) {
    return texture && texture->Upload() ? texture->texture : 0;
}

namespace {
struct Model : Texture {
    std::string owner;
    std::vector<uint16_t> indices;
    std::vector<UV> uv;
    std::vector<uint32_t> colors;
    std::vector<Point> positions;
    uint32_t frames = 0;
    bool logged_draw = false, logged_error = false;
};

struct Draw {
    std::shared_ptr<Model> model;
    float frame, x, y, z, yaw, scale;
    float from, blend, pitch, opacity;
    bool transparent, additive;
    std::vector<Vertex> sprites{};
    uint32_t drawable = 0;
    std::array<float,12> world{};
    uint32_t actor = 0;
    bool screen = false;
    uint32_t tint = 0xffffff;
    float roll = 0;
    float pitch_follow = 1, roll_follow = 1;
};

struct Sound {
    std::string owner;
    std::vector<int16_t> pcm;
};

struct Voice {
    const Sound* sound = nullptr;
    size_t index = 0;
    float gain = 0;
    int channel = 0;
};

struct EngineVoice {
    const Sound* sound = nullptr;
    uint32_t vehicle = 0;
    float cursor = 0, gain = 0, rate = 1, pan = 0;
};
constexpr size_t kTail = 9;
std::array<EngineVoice, kTail + 1> engines{}, next_engines{};

// Loads and submissions are serialized by the Lua lock. The renderer and
// mixer only see complete frames and immutable, fully decoded samples.
std::vector<std::shared_ptr<Model>> models;
std::vector<std::unique_ptr<Sound>> sounds;
std::mutex render_mu, mix_mu;
std::vector<Draw> pending, visible;
std::string paused_owner, rider_owner, visible_rider_owner;
std::array<float,12> rider_frame{};
uint32_t rider_car = 0, visible_rider = 0;
float rider_clearance = -1, visible_clearance = -1;
float projection_x = 0, projection_y = 0;
std::array<Voice, 16> voices{};
size_t model_bytes = 0, texture_bytes = 0, sample_bytes = 0;
bool collecting = false;

const char* Owner(lua_State* L) { return lua_tostring(L, lua_upvalueindex(1)); }

}  // namespace

std::filesystem::path Asset(lua_State* L, const char* suffix) {
    size_t n;
    const char* str = luaL_checklstring(L, 1, &n);
    if (!n || n > 240) return {};
    const std::string rel(str, n);
    if (rel.find('\0') != std::string::npos || rel.find_first_of("\\:") != std::string::npos ||
        rel.front() == '/' || rel.find("..") != std::string::npos || !rel.ends_with(suffix)) return {};
    std::error_code ec;
    auto path = fs::path(Owner(L));
    for (const auto& component : fs::path(rel)) {
        path /= component;
        if (fs::is_symlink(path, ec) || ec) return {};
    }
    if (!fs::is_regular_file(path, ec) || ec) return {};
    return path;
}

namespace {

template<class T>
bool Read(std::ifstream& file, std::vector<T>& data, size_t count) {
    data.resize(count);
    return bool(file.read(reinterpret_cast<char*>(data.data()), count * sizeof(T)));
}

int LoadModel(lua_State* L) {
    auto path = Asset(L, ".m3a");
    if (path.empty() || models.size() >= 128) return 0;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto size = f.tellg();
    f.seekg(0);
    uint32_t h[5]{};
    if (!f.read(reinterpret_cast<char*>(h), sizeof(h)) || (h[0] != 0x3141334d && h[0] != 0x3241334d)) return 0;
    const auto [magic, n, count, frames, side] = h;
    if (!n || n > 65535 || !count || count % 3 || count > 196608 ||
        !frames || frames > 1024 || !std::has_single_bit(side) || side > 1024) return 0;
    const size_t pixels = side * side;
    const size_t colors = magic == 0x3241334d ? n : 0;
    const size_t expected = sizeof(h) + count * 2 + n * sizeof(UV) + colors * 4 + n * frames * sizeof(Point) + pixels * 4;
    if (size != std::streamoff(expected) || model_bytes + expected > kMaxModelBytes ||
        texture_bytes + pixels * 4 > kMaxTextureBytes) return 0;
    auto m = std::make_shared<Model>();
    m->owner = Owner(L);
    m->side = side;
    m->frames = frames;
    if (!Read(f, m->indices, count) || !Read(f, m->uv, n) || (colors && !Read(f, m->colors, colors)) ||
        !Read(f, m->positions, n * frames) || !Read(f, m->pixels, pixels)) return 0;
    for (auto i : m->indices) if (i >= n) return 0;
    for (auto uv : m->uv) if (!(std::abs(uv.u) <= 1024 && std::abs(uv.v) <= 1024)) return 0;
    models.push_back(std::move(m));
    model_bytes += expected;
    texture_bytes += pixels * 4;
    lua_pushinteger(L, models.size());
    return 1;
}

int Submit(lua_State* L) {
    const auto id = luaL_checkinteger(L, 1);
    const float frame = luaL_checknumber(L, 2);
    const float x = luaL_checknumber(L, 3), y = luaL_checknumber(L, 4), z = luaL_checknumber(L, 5);
    const float yaw = luaL_optnumber(L, 6, 0), scale = luaL_optnumber(L, 7, 1);
    float from = frame, blend = 1, pitch = 0, roll = 0, opacity = 1;
    float pitch_follow = 1, roll_follow = 1;
    bool transparent = false, additive = false, screen = false;
    lua_Integer attach = 0, tint = 0xffffff;
    if (!lua_isnoneornil(L, 8)) {
        luaL_checktype(L, 8, LUA_TTABLE);
        auto field = [L](const char* name, float fallback) {
            lua_pushstring(L, name);
            lua_rawget(L, 8);
            const float value = luaL_optnumber(L, -1, fallback);
            lua_pop(L, 1);
            return value;
        };
        from = field("from_frame", frame);
        blend = field("blend", 1);
        pitch = field("pitch", 0);
        roll = field("roll", 0);
        pitch_follow = field("pitch_follow", 1);
        roll_follow = field("roll_follow", 1);
        lua_pushliteral(L, "screen");
        lua_rawget(L, 8);
        screen = lua_toboolean(L, -1);
        lua_pop(L, 1);
        lua_pushliteral(L, "tint");
        lua_rawget(L,8);
        tint = luaL_optinteger(L,-1,0xffffff);
        lua_pop(L,1);
        lua_pushliteral(L, "attach");
        if (lua_rawget(L, 8) != LUA_TNIL) {
            attach = luaL_checkinteger(L,-1);
            if (attach == 0) attach = UINT32_MAX;
        }
        lua_pop(L, 1);
        lua_pushliteral(L, "additive");
        lua_rawget(L, 8);
        additive = lua_toboolean(L, -1);
        lua_pop(L, 1);
        lua_pushliteral(L, "opacity");
        transparent = lua_rawget(L, 8) != LUA_TNIL || additive || screen;
        opacity = luaL_optnumber(L, -1, 1);
        lua_pop(L, 1);
    }
    const auto parent = !attach ? pending.end() : std::find_if(pending.begin(), pending.end(), [&](const Draw& d) {
        return d.drawable && d.actor == attach && d.model->owner == Owner(L);
    });
    const bool rider = attach == UINT32_MAX && rider_car && rider_owner == Owner(L);
    const bool ok = tint >= 0 && tint <= 0xffffff && (!attach || (!screen && (rider || parent != pending.end()))) &&
        collecting && (attach ? attachments < kMaxAttachments : pending.size() < kMaxDraws + replacements + attachments) &&
        id > 0 && size_t(id) <= models.size() &&
        models[id-1]->owner == Owner(L) && frame >= 0 && frame <= models[id-1]->frames - 1 &&
        from >= 0 && from <= models[id-1]->frames - 1 && blend >= 0 && blend <= 1 &&
        std::isfinite(pitch) && std::isfinite(roll) && opacity >= 0 && opacity <= 1 &&
        pitch_follow >= 0 && pitch_follow <= 1 && roll_follow >= 0 && roll_follow <= 1 &&
        (attach || (pitch_follow == 1 && roll_follow == 1)) &&
        std::abs(x) <= 1e5f && std::abs(y) <= 1e5f && std::abs(z) <= 1e5f &&
        std::isfinite(yaw) && scale > 0 && scale <= 100;
    if (ok && opacity > 0) {
        Draw draw{models[id-1], frame, x, y, z, yaw, scale, from, blend, pitch, opacity, transparent, additive};
        draw.screen = screen;
        draw.roll = roll;
        draw.pitch_follow = pitch_follow;
        draw.roll_follow = roll_follow;
        draw.tint = uint32_t(tint);
        if (attach) {
            ++attachments;
            draw.actor = rider ? UINT32_MAX : parent->actor;
            draw.world = rider ? rider_frame : parent->world;
        }
        // A tinted replacement writes depth even for glass. Draw solid
        // occupants first so the glass blends over them, not an empty seat.
        if (attach && !rider && !transparent && !parent->model->colors.empty())
            pending.insert(parent, std::move(draw));
        else
            pending.push_back(std::move(draw));
    }
    lua_pushboolean(L, ok);
    return 1;
}

// Each batch uses one actor texture. Expand billboards once per tick so replaying
// a render pass never accesses Lua or retains references to mutable script data.
int SubmitSprites(lua_State* L) {
    constexpr size_t kFields = 7, kMaxSprites = 512;
    const auto id = luaL_checkinteger(L, 1);
    const float yaw = luaL_checknumber(L, 2), pitch = luaL_checknumber(L, 3);
    const bool additive = lua_toboolean(L, 4);
    luaL_checktype(L, 5, LUA_TTABLE);
    const size_t len = lua_rawlen(L, 5);
    if (!collecting || pending.size() >= kMaxDraws + replacements + attachments || id <= 0 || size_t(id) > models.size() ||
        models[id-1]->owner != Owner(L) || !std::isfinite(yaw) || !std::isfinite(pitch) ||
        !len || len % kFields || len > kFields * kMaxSprites) {
        lua_pushboolean(L, false);
        return 1;
    }
    const float c = std::cos(yaw), s = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    Draw draw{models[id-1], 0,0,0,0,0,1, 0,1,0,1, true,additive};
    draw.sprites.reserve(len / kFields * 4);
    for (size_t i = 0; i < len; i += kFields) {
        double values[kFields];
        for (size_t k = 0; k < kFields; ++k) {
            const bool numeric = lua_rawgeti(L, 5, i + k + 1) == LUA_TNUMBER;
            values[k] = lua_tonumber(L, -1);
            lua_pop(L, 1);
            if (!numeric || !std::isfinite(values[k])) {
                lua_pushboolean(L, false);
                return 1;
            }
        }
        const auto [x, y, z, w, h, angle, argb] = values;
        if (std::abs(x) > 1e5 || std::abs(y) > 1e5 || std::abs(z) > 1e5 ||
            w <= 0 || h <= 0 || w > 100 || h > 100 || argb < 0 || argb > 4294967295. || std::trunc(argb) != argb) {
            lua_pushboolean(L, false);
            return 1;
        }
        const float co = std::cos(angle), si = std::sin(angle);
        for (const auto uv : {UV{0,1}, UV{1,1}, UV{1,0}, UV{0,0}}) {
            const float u = (uv.u - .5f) * w, v = (.5f - uv.v) * h;
            const float right = co*u - si*v, up = si*u + co*v;
            draw.sprites.push_back({float(x) + c*right - s*sp*up, float(y) + cp*up,
                                    float(z) + s*right + c*sp*up, uint32_t(argb), uv});
        }
    }
    pending.push_back(std::move(draw));
    lua_pushboolean(L, true);
    return 1;
}

int LoadSound(lua_State* L) {
    const auto path = Asset(L, ".pcm");
    if (path.empty() || sounds.size() >= 512) return 0;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const std::streamoff bytes = f.tellg();
    if (bytes <= 0 || bytes % 2 || bytes > 48000 * 2 * 10 || sample_bytes + bytes > kMaxSampleBytes) return 0;
    f.seekg(0);
    auto sound = std::make_unique<Sound>();
    sound->owner = Owner(L);
    if (!Read(f, sound->pcm, bytes / 2)) return 0;
    sounds.push_back(std::move(sound));
    sample_bytes += bytes;
    lua_pushinteger(L, sounds.size());
    return 1;
}

int Play(lua_State* L) {
    const auto id = luaL_checkinteger(L, 1);
    const float gain = luaL_optnumber(L, 2, 1);
    const auto channel = luaL_optinteger(L, 3, 0);
    bool started = false;
    if (id > 0 && size_t(id) <= sounds.size() && sounds[id-1]->owner == Owner(L) &&
        gain > 0 && gain <= 1 && channel >= 0 && channel <= 16) {
        std::lock_guard lock(mix_mu);
        if (channel) {
            for (auto& v : voices) {
                if (v.sound && v.channel == channel && v.sound->owner == sounds[id-1]->owner) v = {};
            }
        }
        for (auto& v : voices) {
            if (v.sound) continue;
            v = {sounds[id-1].get(), 0, gain / 32768.0f, static_cast<int>(channel)};
            started = true;
            break;
        }
    }
    lua_pushboolean(L, started);
    return 1;
}

}  // namespace

bool ReplaceActor(const char* dir, int64_t id, float frame, const float matrix[12], uint32_t drawable, uint32_t actor, float from, float blend) {
    if (!collecting || (!drawable && !actor) || id <= 0 || size_t(id) > models.size() ||
        models[id-1]->owner != dir || !(frame >= 0 && frame <= models[id-1]->frames - 1) ||
        !(from >= 0 && from <= models[id-1]->frames - 1 && blend >= 0 && blend <= 1) ||
        replacements >= kMaxReplacements ||
        std::any_of(pending.begin(), pending.end(), [=](const Draw& d) { return drawable ? d.drawable == drawable : d.actor == actor; })) return false;
    Draw draw{models[id-1],frame,0,0,0,0,1,from,blend,0,1,false,false};
    draw.drawable = drawable;
    draw.actor = actor;
    std::copy_n(matrix,12,draw.world.begin());
    pending.push_back(std::move(draw));
    ++replacements;
    return true;
}

static bool WorldVisible() {
    const auto& t = Telemetry();
    if (t.in_city_map || t.in_save_screen) return false;
    return static_cast<UiContext>(t.ui_context.load()) == UiContext::Gameplay || player::PausedView();
}

void RiderAnchor(const char* owner, const float matrix[12], uint32_t car, float clearance) {
    rider_owner = owner;
    rider_car = car;
    rider_clearance = clearance;
    std::copy_n(matrix,12,rider_frame.begin());
}

// Simulation and draw can be a frame apart. Only live rider attachments follow
// the model pass; the parked personal vehicle has a separate saved transform.
void RiderRenderPose(uint32_t car, const float matrix[12]) {
    std::lock_guard lock(render_mu);
    if (!car || car != visible_rider || visible_clearance < 0 || player::PausedView()) return;
    for (int i=0; i<9; i+=3) {
        const float n = matrix[i]*matrix[i]+matrix[i+1]*matrix[i+1]+matrix[i+2]*matrix[i+2];
        if (!(n>.95f && n<1.05f && std::abs(matrix[9+i/3])<100000)) return;
    }
    for (auto& draw : visible) {
        if (draw.actor!=UINT32_MAX || draw.drawable || draw.model->owner!=visible_rider_owner) continue;
        std::copy_n(matrix,12,draw.world.begin());
        for (int i=0;i<3;++i) draw.world[9+i] -= matrix[3+i]*visible_clearance;
    }
}

bool HideRider(uint32_t car) {
    if (!car || !WorldVisible()) return false;
    std::lock_guard lock(render_mu);
    return car == visible_rider;
}

bool Project(float right, float up, float depth, float zoom, float& x, float& y) {
    std::lock_guard lock(render_mu);
    if (!(depth > .01f && projection_x > 0 && projection_y > 0)) return false;
    x = .5f + right*projection_x*zoom/(2*depth);
    y = .5f - up*projection_y*zoom/(2*depth);
    return x >= 0 && x <= 1 && y >= 0 && y <= 1;
}

bool Replaced(uint32_t drawable) {
    if (!drawable || !WorldVisible()) return false;
    std::lock_guard lock(render_mu);
    return std::any_of(visible.begin(), visible.end(), [=](const Draw& d) {
        return d.drawable == drawable && !d.model->logged_error && d.model->Upload();
    });
}

bool Engine(const char* dir, uint32_t vehicle, int64_t id, float gain, float rate, float pan, bool one_shot) {
    if (!collecting || id <= 0 || size_t(id) > sounds.size() || sounds[id-1]->owner != dir ||
        !(gain >= 0 && gain <= 1 && rate >= .25f && rate <= 4 && std::abs(pan) <= 1)) return false;
    // Slot zero stays available for the local car even in dense traffic.
    if (one_shot && vehicle) return false;
    auto slot = next_engines.begin() + (one_shot ? kTail : 0);
    if (vehicle) {
        slot = std::find_if(slot+1, next_engines.begin()+kTail, [=](const auto& v) {
            return !v.sound || v.vehicle == vehicle;
        });
        if (slot == next_engines.begin()+kTail) return false;
    }
    *slot = {sounds[id-1].get(),vehicle,0,gain/32768.f,rate,pan};
    return true;
}

void CancelCruise() {
    next_engines = {};
    replacements = attachments = 0;
    std::erase_if(pending, [](const Draw& d) { return d.actor; });
    std::lock_guard lock(render_mu);
    visible_rider = rider_car = 0;
    std::erase_if(visible, [](const Draw& d) { return d.actor; });
    std::lock_guard audio(mix_mu);
    engines = {};
}

void Register(lua_State* L, const std::string& dir) {
    auto bind = [&](const char* name, lua_CFunction fn) {
        lua_pushlstring(L, dir.data(), dir.size());
        lua_pushcclosure(L, fn, 1);
        lua_setfield(L, -2, name);
    };
    lua_newtable(L);
    bind("load", LoadModel);
    bind("draw", Submit);
    bind("sprites", SubmitSprites);
    lua_setfield(L, -2, "actor");
    lua_newtable(L);
    bind("load", LoadSound);
    bind("play", Play);
    lua_setfield(L, -2, "sfx");
}

void MixInto(float* out, uint32_t frames, uint32_t channels) {
    if (!out || !channels) return;
    std::unique_lock lock(mix_mu, std::try_to_lock);
    if (!lock) return;
    for (auto& v : voices) {
        if (!v.sound) continue;
        const auto& samples = v.sound->pcm;
        const auto n = std::min<size_t>(frames, samples.size() - v.index);
        for (size_t i = 0; i < n; ++i) {
            const float value = samples[v.index++] * v.gain;
            out[i * channels] += value;
            if (channels > 1) out[i * channels + 1] += value;
        }
        if (v.index == samples.size()) v = {};
    }
    for (auto& v : engines) {
        if (!v.sound) continue;
        const auto& pcm = v.sound->pcm;
        const float left = v.gain * std::min(1.f,1-v.pan);
        const float right = v.gain * std::min(1.f,1+v.pan);
        const bool loop = &v != &engines[kTail];
        for (uint32_t i=0; i<frames; ++i) {
            if (v.cursor >= pcm.size()) break;
            const auto at = size_t(v.cursor);
            const float a = pcm[at], b = at+1 < pcm.size() ? pcm[at+1] : loop ? pcm[0] : 0;
            const float sample = a + (b-a)*(v.cursor-at);
            out[i*channels] += sample * (channels == 1 ? v.gain : left);
            if (channels > 1) out[i*channels+1] += sample * right;
            v.cursor += v.rate;
            while (loop && v.cursor >= pcm.size()) v.cursor -= pcm.size();
        }
    }
}

void BeginTick() {
    replacements = attachments = 0;
    next_engines = {};
    paused_owner.clear();
    rider_car = 0;
    pending.clear();
    collecting = true;
}

void KeepPausedFrame(const std::string& dir) {
    // The Cruise script gets nil during pause. Keep its last world-space pose,
    // including attached parts, without re-running Lua or advancing simulation.
    paused_owner = dir;
}

void EndTick() {
    collecting = false;
    {
        std::lock_guard lock(mix_mu);
        for (auto& v : next_engines) {
            if (!v.sound) continue;
            for (const auto& old : engines) {
                if ((&old == &engines[kTail]) != (&v == &next_engines[kTail])) continue;
                if (old.vehicle == v.vehicle && old.sound == v.sound) v.cursor = old.cursor;
            }
        }
        engines = next_engines;
    }
    std::lock_guard lock(render_mu);
    if (paused_owner.empty()) {
        visible_rider = rider_car;
        visible_rider_owner = rider_owner;
        visible_clearance = rider_clearance;
        visible.swap(pending);
    } else {
        std::erase_if(visible, [](const Draw& d) { return d.screen || d.model->owner != paused_owner; });
        size_t draws = std::count_if(visible.begin(), visible.end(), [](const Draw& d) { return !d.drawable && !d.actor; });
        for (auto& draw : pending) {
            if (draws == kMaxDraws) break;
            if (draw.screen || draw.model->owner == paused_owner) continue;
            visible.push_back(std::move(draw));
            ++draws;
        }
        pending.clear();
    }
}

void Clear() {
    {
        std::lock_guard lock(render_mu);
        visible_rider = rider_car = 0;
        projection_x = projection_y = 0;
        visible.clear();
        pending.clear();
        models.clear();
        collecting = false;
        model_bytes = texture_bytes = 0;
    }
    std::lock_guard lock(mix_mu);
    voices = {};
    engines = next_engines = {};
    sounds.clear();
    sample_bytes = 0;
}

void Render() {
    std::lock_guard lock(render_mu);
    if (!WorldVisible()) return;
    const bool paused = player::PausedView();
    const auto& lens = d3d::State().transforms[3];
    if (!paused && std::abs(lens[11]) > .5f && std::abs(lens[15]) < .01f) {
        const float scale = std::abs(lens[11])*player::CameraZoom();
        projection_x = std::abs(lens[0])/scale;
        projection_y = std::abs(lens[5])/scale;
    }
    if (visible.empty()) return;
    auto state = std::make_unique<gpu::State>(d3d::State());
    auto& s = *state;
    s.vs.reset();
    s.ps.reset();
    s.vs_handle = 0x142; // XYZ, diffuse, UV. Same 24-byte stride as the OBJ submission path.
    s.streams = {};
    s.textures = {};
    s.palettes = {};
    s.index_buffer = s.index_data = s.base_vertex = 0;
    s.tss = {};
    for (auto& t : s.tss) t[gpu::kTssColorOp] = t[gpu::kTssAlphaOp] = 1;
    auto& t = s.tss[0];
    t[gpu::kTssColorOp] = t[gpu::kTssAlphaOp] = 2;
    t[gpu::kTssColorArg1] = t[gpu::kTssAlphaArg1] = 2;
    t[gpu::kTssResultArg] = 1;
    t[gpu::kTssMinFilter] = t[gpu::kTssMagFilter] = 2;
    t[gpu::kTssAddressU] = t[gpu::kTssAddressV] = t[gpu::kTssAddressW] = 3;
    for (auto key : {gpu::kRsVertexBlend, gpu::kRsLighting, gpu::kRsTwoSidedLighting, gpu::kRsStencilEnable, gpu::kRsSpecularEnable,
                     gpu::kRsFogEnable, gpu::kRsPsTextureModes, gpu::kRsZBias}) s.rs[key] = 0;
    s.rs[gpu::kRsZEnable] = 1;
    s.rs[gpu::kRsCullMode] = 0;  // The Vulkan backend enables triangle culling for any nonzero value.
    s.rs[gpu::kRsFillMode] = s.rs[gpu::kRsBackFillMode] = 3;
    s.simple[gpu::kMSolidOffsetEnable >> 2] = s.simple[gpu::kMAlphaTestEnable >> 2] = 0;
    s.simple[gpu::kMSrcBlend >> 2] = 0x302; // source alpha
    s.simple[gpu::kMBlendOp >> 2] = 0x8006;
    s.simple[gpu::kMZFunc >> 2] = 0x203;
    s.simple[gpu::kMColorWriteEnable >> 2] = 0x00010101;
    std::vector<Vertex> vertices;
    std::vector<uint16_t> quads;
    const auto view = s.transforms[2], projection = s.transforms[3];
    for (const auto& draw : visible) {
        if (paused && draw.screen) continue;
        auto& m = *draw.model;
        if (!m.Upload()) {
            if (!m.logged_error) WriteModLog(m.owner, logx::Level::Warn, "actor: texture allocation failed");
            m.logged_error = true;
            continue;
        }
        s.textures[0] = m.texture;
        s.rs[gpu::kRsZEnable] = !draw.screen;
        s.transforms[2] = view;
        s.transforms[3] = projection;
        const bool tinted = !m.colors.empty() && draw.sprites.empty();
        s.simple[gpu::kMBlendEnable >> 2] = draw.transparent || tinted;
        s.simple[gpu::kMDestBlend >> 2] = draw.additive ? 1 : 0x303;
        s.simple[gpu::kMZWriteEnable >> 2] = !draw.transparent;
        t[gpu::kTssAlphaOp] = draw.transparent || tinted ? 4 : 2;
        t[gpu::kTssColorOp] = tinted || draw.tint != 0xffffff || !draw.sprites.empty() ? 4 : 2;
        if (!draw.sprites.empty()) {
            s.transforms[256] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
            const auto count = draw.sprites.size() / 4 * 6;
            while (quads.size() < count) {
                const auto base = uint16_t(quads.size() / 6 * 4);
                for (const auto index : {0,1,2,0,2,3}) quads.push_back(base + index);
            }
            if (!d3d::SubmitModTriangles(s, draw.sprites.data(), draw.sprites.size() * sizeof(Vertex), quads.data(), count) && !m.logged_error) {
                WriteModLog(m.owner, logx::Level::Warn, "actor: sprite batch submission failed");
                m.logged_error = true;
            }
            continue;
        }
        const auto color = (uint32_t(std::lround(draw.opacity * 255)) << 24) | draw.tint;
        const float c = std::cos(draw.yaw) * draw.scale, r = std::sin(draw.yaw) * draw.scale;
        const float cp = std::cos(draw.pitch), sp = std::sin(draw.pitch);
        s.transforms[256] = {c,0,r,0, -r*sp,draw.scale*cp,c*sp,0, -r*cp,-draw.scale*sp,c*cp,0,
                             draw.x,draw.y,draw.z,1};
        if (draw.roll != 0 && !draw.screen) {
            const float cr = std::cos(draw.roll), sr = std::sin(draw.roll);
            auto& m = s.transforms[256];
            for (int j=0; j<3; ++j) {
                const float right = m[j], up = m[4+j];
                m[j] = cr*right - sr*up;
                m[4+j] = sr*right + cr*up;
            }
        }
        if (draw.drawable) {
            const auto& w = draw.world;
            s.transforms[256] = {w[0],w[1],w[2],0,w[3],w[4],w[5],0,w[6],w[7],w[8],0,w[9],w[10],w[11],1};
        } else if (draw.actor) {
            const auto& w = draw.world;
            const auto local = s.transforms[256];
            auto orientation = w;
            if (draw.pitch_follow != 1 || draw.roll_follow != 1) {
                // The seat follows the complete parent transform. Only the
                // actor's orientation is leveled, including live render poses.
                const float back_length = std::hypot(w[6], w[7], w[8]);
                const float right_length = std::hypot(w[0], w[1], w[2]);
                const float up_length = std::hypot(w[3], w[4], w[5]);
                const float pitch = std::asin(std::clamp(-w[7] / std::max(back_length, 1e-6f), -1.f, 1.f));
                const float yaw = std::hypot(w[6], w[8]) > 1e-5f
                    ? std::atan2(w[6], w[8]) : std::atan2(-w[2], w[0]);
                const float roll = std::atan2(-w[1] / std::max(right_length, 1e-6f),
                                              w[4] / std::max(up_length, 1e-6f));
                const float cy = std::cos(yaw), sy = std::sin(yaw);
                const float cp = std::cos(pitch * draw.pitch_follow), sp = std::sin(pitch * draw.pitch_follow);
                const float cr = std::cos(roll * draw.roll_follow), sr = std::sin(roll * draw.roll_follow);
                const float right[] = {cy, 0, -sy}, up[] = {sy*sp, cp, cy*sp}, back[] = {sy*cp, -sp, cy*cp};
                for (int j = 0; j < 3; ++j) {
                    orientation[j] = (cr*right[j]-sr*up[j]) * right_length;
                    orientation[3+j] = (sr*right[j]+cr*up[j]) * up_length;
                    orientation[6+j] = back[j] * back_length;
                }
            }
            for (int row = 0; row < 4; ++row) {
                const auto i = 4*row;
                const auto& basis = row == 3 ? w : orientation;
                for (int j = 0; j < 3; ++j) {
                    s.transforms[256][i+j] = local[i]*basis[j] + local[i+1]*basis[3+j] +
                                             local[i+2]*basis[6+j] + (row == 3 ? w[9+j] : 0);
                }
            }
        } else if (draw.screen) {
#ifdef MC3DR_MOD_HOST_TEST
            const float aspect = 16.f / 9.f;
#else
            const float aspect = Aspect();
#endif
            s.transforms[2] = s.transforms[3] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
            // XY in viewport fractions, model units in screen heights. Flatten depth.
            s.transforms[256] = {2*c/aspect,-2*r,0,0, 2*r/aspect,2*c,0,0,
                                 0,0,0,0, 2*draw.x-1,1-2*draw.y,.5f,1};
        }
        vertices.resize(m.uv.size());
        auto sample = [&](float pose, float weight) {
            const auto frame = static_cast<uint32_t>(pose);
            const auto* a = m.positions.data() + frame * m.uv.size();
            const auto* b = frame + 1 < m.frames ? a + m.uv.size() : a;
            auto lerp = [f = pose - frame](float x, float y) { return (x + f * (y - x)) / 4096.f; };
            for (size_t i = 0; i < vertices.size(); ++i) {
                auto& v = vertices[i];
                const float x = lerp(a[i].x,b[i].x), y = lerp(a[i].y,b[i].y), z = lerp(a[i].z,b[i].z);
                if (weight == 1) v = {x, y, z, color, m.uv[i]};
                else {
                    v.x += weight * (x - v.x);
                    v.y += weight * (y - v.y);
                    v.z += weight * (z - v.z);
                }
            }
        };
        if (draw.blend < 1) sample(draw.from, 1);
        if (draw.blend > 0) sample(draw.frame, draw.blend);
        if (tinted) {
            for (size_t i = 0; i < vertices.size(); ++i) {
                const auto rgba = m.colors[i];
                const auto alpha = uint32_t(std::lround((rgba >> 24) * draw.opacity));
                uint32_t rgb = rgba & 0xffffff;
                if (draw.tint != 0xffffff) {
                    rgb = 0;
                    for (int shift : {0,8,16}) {
                        const auto channel = ((rgba >> shift) & 255) * ((draw.tint >> shift) & 255);
                        rgb |= ((channel+127)/255) << shift;
                    }
                }
                vertices[i].color = (alpha << 24) | rgb;
            }
        }
        const bool ok = d3d::SubmitModTriangles(s, vertices.data(), vertices.size() * sizeof(Vertex),
                                               m.indices.data(), m.indices.size());
        if (ok && !m.logged_draw && Opt().verbose_logs) {
            WriteModLog(m.owner, logx::Level::Info, "actor: first submission, triangles=" +
                        std::to_string(m.indices.size() / 3) + " frames=" + std::to_string(m.frames));
            m.logged_draw = true;
        } else if (!ok && !m.logged_error) {
            WriteModLog(m.owner, logx::Level::Warn, "actor: draw submission failed");
            m.logged_error = true;
        }
    }
}

}  // namespace game::mods::media
