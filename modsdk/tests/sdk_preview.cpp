#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "app/app.h"
#include "common/options.h"
#include "core/input.h"
#include "game/aspect_fix.h"
#include "game/mod_controls.h"
#include "game/guest_mem_safe.h"
#include "game/mod_log.h"
#include "game/mod_cars.h"
#include "game/mod_lua.h"
#include "game/mod_media.h"
#include "game/mod_player.h"
#include "game/train_audio.h"
#include "game/mod_radio.h"
#include "game/mod_scale.h"
#include "game/mod_vehicle.h"
#include "game/mod_world.h"
#include "game/touch_context.h"
#include "host.h"
#include "gpu/state.h"
static size_t triangles;
static float first_actor_x;
static size_t actor_draws;
static bool saw_blended_actor, saw_sprite_batch;
static bool saw_screen, saw_attachment, check_occupant_order, saw_live_rider;
struct CarBatch {
    float x, world_x, roll, steer;
    std::array<float, 3> diffuse;
    uint32_t base_op, overlay_op;
    std::array<float, 16> world;
};
static std::vector<CarBatch> car_batches;
static bool capture_car;
static bool capture_actor_matrices;
static std::vector<std::array<float, 16>> actor_matrices;
namespace d3d {
gpu::State& State() { static gpu::State s; return s; }
bool SubmitModTriangles(gpu::State& s, const void* v, uint32_t bytes, const uint16_t* indices, uint32_t count) {
    assert(v && bytes && bytes <= (2u<<20) && count && count%3==0);
    if (s.vs_handle == 0x142) {
        assert(s.rs[gpu::kRsCullMode] == 0);
        const bool screen = !s.rs[gpu::kRsZEnable];
        const auto& world = s.transforms[256];
        if (capture_actor_matrices) actor_matrices.push_back(world);
        if (screen) {
            assert(s.transforms[2] == s.transforms[3] && s.transforms[2][15] == 1);
            assert(!s.simple[gpu::kMZWriteEnable >> 2] && s.simple[gpu::kMBlendEnable >> 2]);
            if (bytes == 3 * 24) {
                assert(world[12] == -.5f && world[13] == .5f && world[14] == .5f);
                assert(world[0] == .5625f && world[5] == 1);
                uint32_t color;
                std::memcpy(&color,static_cast<const uint8_t*>(v)+12,sizeof(color));
                assert((color & 0xff00ff) == 0 && (color & 0xff00) != 0);
                saw_screen = true;
            }
        } else {
            assert(s.transforms[2] == State().transforms[2] && s.transforms[3] == State().transforms[3]);
            if (bytes == 3 * 24 && world[12] == 12 && world[14] == 11) saw_attachment = true;
            if (bytes == 3 * 24 && world[12] == 14 && world[14] == 13 &&
                std::abs(world[13]-2)<.001f && std::abs(world[1]+std::sin(.2f))<.001f) saw_live_rider = true;
            if (check_occupant_order && bytes == 3 * 24 && world[12] == 10 && world[14] == 7) {
                assert(saw_attachment);
                check_occupant_order = false;
            }
        }
        const bool transparent = s.simple[gpu::kMBlendEnable >> 2];
        const bool tinted = transparent && s.simple[gpu::kMZWriteEnable >> 2];
        if (tinted) assert(s.tss[0][gpu::kTssColorOp] == 4);
        else assert(s.simple[gpu::kMZWriteEnable >> 2] == !transparent);
        assert(s.simple[gpu::kMZFunc >> 2] == 0x203);
        assert(!s.simple[gpu::kMSolidOffsetEnable >> 2]);
        if (transparent) {
            assert(s.tss[0][gpu::kTssAlphaOp] == 4 && s.simple[gpu::kMSrcBlend >> 2] == 0x302);
            if (s.tss[0][gpu::kTssColorOp] == 4 && bytes == 8 * 24 && s.simple[gpu::kMDestBlend >> 2] == 1) {
                uint32_t tint;
                std::memcpy(&tint, static_cast<const uint8_t*>(v)+12, sizeof(tint));
                if (tint == 0x80402010) {
                    float xyz[3];
                    std::memcpy(xyz, v, sizeof(xyz));
                    assert(count == 12 && xyz[0] == 2 && xyz[1] == 2 && xyz[2] == 5);
                    assert(s.transforms[256][0] == 1 && s.transforms[256][12] == 0);
                    saw_sprite_batch = true;
                }
            }
            if (bytes == 3 * 24 && !tinted && !screen) {
                float x;
                std::memcpy(&x, v, sizeof(x));
                assert(x == .375f && static_cast<const uint8_t*>(v)[15] == 128);
                assert(s.simple[gpu::kMDestBlend >> 2] == 1 && s.transforms[256][9] < -.99f);
                saw_blended_actor = true;
            }
        }
        assert(s.textures[0] && s.tss[0][gpu::kTssColorArg1] == 2);
        std::memcpy(&first_actor_x, v, sizeof(float));
        ++actor_draws;
    } else {
        const bool textured = s.vs_handle == 0x112;
        assert(textured || s.vs_handle == 0x12);
        assert(bool(s.textures[0]) == textured);
        if (capture_car) {
            assert(bytes == 3 * (textured ? 32 : 24));
            if (textured) {
                float uv[2];
                std::memcpy(uv, static_cast<const uint8_t*>(v) + 24, sizeof(uv));
                assert(uv[0] == .25f && uv[1] == .75f);
                assert(!s.tss[0][gpu::kTssTextureTransformFlags]);
            }
            const auto& world = s.transforms[256];
            float x;
            std::memcpy(&x, v, sizeof(x));
            car_batches.push_back({x, world[12], world[5], world[0],
                                   {s.material[0], s.material[1], s.material[2]},
                                   s.tss[0][gpu::kTssColorOp], s.tss[1][gpu::kTssColorOp], world});
            assert(bool(s.textures[1]) == (s.tss[1][gpu::kTssColorOp] == 14));
        }
    }
    const uint32_t stride = s.vs_handle == 0x112 ? 32 : 24;
    assert(bytes % stride == 0);
    for (uint32_t i=0;i<count;++i) assert(indices[i]<bytes/stride);
    triangles += count/3;
    return true;
}
}

namespace fs = std::filesystem;
using namespace game::mods;

static fs::path root;
static uint8_t memory[6 << 20];
static bool cruise, race, replay, reflection, zero_cost;
static uint32_t caller;
static std::vector<Matrix34> submitted;
static std::vector<Matrix34> flame_capture;
static bool flame_called;
static uint32_t flame_captured_count;
static std::string native_log;
static bool ground_probe_enabled;
static float ground_probe_y;
static size_t ground_probe_calls;
constexpr uint32_t kTrafficPool = 0x37000, kTrafficStride = 0x21c, kTrafficCount = 13;
constexpr uint32_t kPedPool = 0x39000, kPedStride = 0x190;
static bool wall, side_wall, seam, camera_allocated;
static Matrix34 rendered_view;
extern "C" void sub_00138750(X86Context&, uint8_t*);
extern "C" void sub_002C4230(X86Context&, uint8_t*);
extern "C" void sub_002C84D0(X86Context&, uint8_t*);
extern "C" void sub_0006EE30(X86Context&, uint8_t*);
static uint32_t ambient_camera, ambient_player;
static unsigned drive_activations;
void x86_icall(X86Context&, uint8_t*, uint32_t target) {
    std::fprintf(stderr, "Unexpected native test call: %08x\n", target);
    std::abort();
}
extern "C" void sub_002A73C0(X86Context& ctx, uint8_t*) {
    const auto slot = kernel::R32(ctx.esp + 4);
    assert(ctx.ecx == 0x22000 && slot == 3 && kernel::R32(ctx.esp + 8) == 0x16000);
    assert(!kernel::R32(ctx.esp + 12) && memory[0x23000 + slot] == 2);
    memory[0x23000 + slot] = 1;
    ++drive_activations;
    ctx.esp += 16;
}
extern "C" void __imp__sub_0006EE30(X86Context& ctx, uint8_t*) {
    ambient_camera = kernel::R32(ctx.esp+4);
    ambient_player = kernel::R32(ctx.esp+8);
    ctx.esp += 16;
}
extern "C" void sub_002D3DA0(X86Context& ctx, uint8_t* base) {
    std::memcpy(rendered_view.data(), base + kernel::R32(ctx.esp + 4), sizeof(rendered_view));
    ctx.esp += 4;
}
extern "C" void sub_002D4AE0(X86Context& ctx, uint8_t*) { ctx.esp += 20; }

fs::path app::ExeDir() { return root; }
game::Options& game::Opt() { static Options o; return o; }
void host::ShowModMessageDialog(const std::string&, const std::string&) {}
void host::ShowModToast(const std::string&) {}
void touch::PressCamera(input::Pad& pad) { pad.analog[4] = 255; }
void logx::Write(Level, const char* fmt, ...) {
    char text[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    native_log += text;
}

namespace kernel { uint8_t* g_base = memory; }
namespace mem {
uint8_t* Base() { return memory; }
bool IsCommitted(uint32_t va) { return va < sizeof(memory); }
uint32_t AllocSystem(uint32_t bytes, uint32_t) {
    assert(!camera_allocated && bytes == 2 * sizeof(Matrix34));
    camera_allocated = true;
    return 0x2a000;
}
void FreeSystem(uint32_t va) {
    assert(camera_allocated && va == 0x2a000);
    camera_allocated = false;
}
}
namespace online { bool IsInOnlineRaceSession() { return race; } }
namespace game::cheats {
bool IsOnlineCruiseActive() { return cruise; }
bool IsZeroCostActive() { return zero_cost; }
bool IsNativeReplayPlaybackActive() { return replay; }
float ReadVehInstRestClearance(uint32_t sim, uint32_t collider) {
    assert(sim == 0x15000 && collider == 0x16000);
    return .4f;
}
bool CastModWorldRay(X86Context&, uint8_t*, float x, float y, float z,
                     float bx, float by, float bz, float* hit, uint32_t exclude, float* normal) {
    assert(exclude == 0x14000);
    if (!wall && !(side_wall && bx > x)) return false;
    if (normal && side_wall) normal[0] = -1;
    hit[0] = x + (bx-x)*.01f;
    hit[1] = y + (by-y)*.01f;
    hit[2] = z + (bz-z)*.01f;
    return true;
}
void SyncColliderNoSweepAfterPlace(uint32_t sim, uint32_t inst, const float* matrix, const float* ics);
void PlaceModVehicle(X86Context&, uint8_t* base, uint32_t car, uint32_t inst, float* matrix, bool) {
    assert(car == 0x13000 && inst == 0x14000);
    SyncColliderNoSweepAfterPlace(safe_mem::Read32(car + 8), inst, matrix, nullptr);
}
void SyncModTraffic(X86Context&, uint8_t* base, uint32_t addr, const float* matrix, float speed, float) {
    assert(addr == 0x30000);
    std::memcpy(base + addr + 0x34, matrix, sizeof(Matrix34));
    std::memcpy(base + addr + 0x74, matrix, sizeof(Matrix34));
    std::memcpy(base + addr + 0xe0, &speed, sizeof(speed));
}
bool ProbeWorldGroundY(X86Context&, uint8_t*, float, float z, float top_y, float bot_y, float& out_y,
                       uint32_t exclude) {
    const auto offset = exclude - (kTrafficPool + 0x24);
    assert(!exclude || exclude == 0x14000 || exclude == 0x30024 ||
           (offset % kTrafficStride == 0 && offset / kTrafficStride < kTrafficCount));
    if (exclude && player::IgnoreProbe(exclude, 0x40000)) return false;
    ++ground_probe_calls;
    if (seam && std::abs(z - 9.85f) < .03f) return false;
    if (!ground_probe_enabled || ground_probe_y > top_y || ground_probe_y < bot_y) return false;
    out_y = ground_probe_y;
    return true;
}
}

constexpr uint32_t kModel = 0x18000, kPart = 0x20000, kStack = 0x40000;
constexpr uint32_t kPacked = 0x507BB0, kDevice = 0x5597D8;
constexpr Matrix34 wheel{1,0,0, 0,1,0, 0,0,1, 11,22,33};
constexpr Matrix34 resized{4,0,0, 0,3,0, 0,0,2, 14,26,36};

X86_EXTERN_FUNC(sub_000E32A0);
X86_FUNC(__imp__sub_000E32A0) {
    Matrix34 matrix;
    std::memcpy(matrix.data(), base + kernel::R32(ctx.esp + 4), sizeof(matrix));
    submitted.push_back(matrix);
    std::memcpy(base + kPacked, matrix.data(), sizeof(matrix));
    for (int i = 0; i < 4; ++i) std::memcpy(base + kDevice + 16*i, matrix.data() + 3*i, 12);
    ctx.eax = 0;
    ctx.esp += 4;
}

X86_EXTERN_FUNC(sub_00113F20);
X86_FUNC(__imp__sub_00113F20) {
    flame_called = true;
    flame_capture.clear();
    const uint32_t nos_fx = ctx.ecx;
    const uint32_t model = kernel::R32(nos_fx);
    const uint32_t model_data = kernel::R32(model + 0x18u);
    const uint32_t upgrades = kernel::R32(model + 0x2F0u);
    const uint32_t skeleton = kernel::R32(model + 0xD0u);
    const uint32_t palette = kernel::R32(skeleton + 0x0Cu);
    if (base[upgrades + 0x11E8u] != 0u) {
        const uint32_t idx = kernel::R32(upgrades + 0x11E4u);
        const uint32_t count = kernel::R32(model_data + 0x170Cu + idx * 4u);
        flame_captured_count = count;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t bone = kernel::R32(model_data + 0x296Cu + idx * 16u + i * 4u);
            Matrix34 m{};
            std::memcpy(m.data(), base + palette + bone * sizeof(Matrix34), sizeof(Matrix34));
            flame_capture.push_back(m);
        }
    } else {
        flame_captured_count = 0xFFFFFFFFu;
    }
    ctx.esp += 8u;
}

X86_FUNC(__imp__sub_000FDC60) {
    X86_PUSH32(kPart);
    X86_PUSH32(caller);
    sub_000E32A0(ctx, base);
    assert(ctx.esp == kStack - 4 && kernel::R32(ctx.esp) == kPart);
    if (reflection) std::memset(base + kDevice, 0, 64);
    ctx.esp += 12;
    ctx.eax = 42;
}

static void draw(bool scaled) {
    submitted.clear();
    X86Context ctx{};
    ctx.esp = kStack;
    ctx.ecx = kModel;
    vehicle::DrawCarModel(ctx, memory);
    assert(ctx.esp == kStack + 8 && ctx.eax == 42);
    assert(submitted.size() == (scaled && !reflection ? 2u : 1u));
    assert(submitted.front() == (scaled ? resized : wheel));
    assert(std::memcmp(memory + kPart, wheel.data(), sizeof(wheel)) == 0);
    assert(std::memcmp(memory + kPacked, wheel.data(), sizeof(wheel)) == 0);
    if (reflection) assert(kernel::R32(kDevice) == 0);
    else assert(submitted.back() == wheel);
}

static std::vector<world::CarPart> parts;
static bool draw_ready;

bool game::mods::world::DrawCarParts(const X86Context&, uint8_t*, const std::vector<CarPart>& batch) {
    parts = batch;
    return draw_ready;
}

X86_EXTERN_FUNC(__imp__sub_00271E20);
X86_EXTERN_FUNC(__imp__sub_0026BD10);
X86_EXTERN_FUNC(sub_00272010);
X86_FUNC(__imp__sub_0026BB80) {
    const uint32_t index = kernel::R32(ctx.esp + 4);
    auto& count = base[ctx.ecx + 0x504];
    assert(index < count);
    auto* slot = base + ctx.ecx + 0x508 + index * 0x108;
    std::memmove(slot, slot + 0x108, (--count - index) * 0x108);
    base[ctx.ecx + 0x505] = 0;
    ctx.esp += 8;
}

X86_EXTERN_FUNC(sub_0026BB80);

static void check_draw() {
    const Matrix34 frame{0,0,-1, 0,1,0, 1,0,0, 10,20,30};
    const auto world = Scale3{2,3,4}.World(1.57079633f, 10,20,30);
    assert(std::abs(world[2] + 2) < 1e-5 && std::abs(world[6] - 4) < 1e-5);
    assert(world[4] == 3 && world[9] == 10 && world[10] == 20 && world[11] == 30);
    kernel::W32(0x558814, 0x11000);
    kernel::W32(0x11008, 0x12000);
    kernel::W32(0x12014, 0x13000);
    kernel::W32(0x1301C, 0x14000);
    kernel::W32(kModel - 4, 0x13000);
    std::memcpy(memory + 0x14010, frame.data(), sizeof(frame));
    std::memcpy(memory + kPart, wheel.data(), sizeof(wheel));
    auto& ui = game::Telemetry().ui_context;
    ui.store(static_cast<uint8_t>(game::UiContext::Gameplay));
    caller = 0xE9450;
    draw(false);
    assert(vehicle::SetScale({2,3,4}));
    for (auto pc : {0xE9450, 0xE94EA, 0x1B5E66, 0x106226}) {
        caller = pc;
        draw(true);
    }
    reflection = true;
    draw(true);
    reflection = false;
    for (bool* flag : {&cruise, &race, &replay}) {
        *flag = true;
        draw(false);
        *flag = false;
    }
    kernel::W32(kModel - 4, 0x15000);
    draw(false);
    kernel::W32(kModel - 4, 0x13000);
    caller = 0x12345;
    draw(false);
    caller = 0xE9450;
    ui.store(static_cast<uint8_t>(game::UiContext::Loading));
    draw(false);
    assert(std::memcmp(memory + 0x14010, frame.data(), sizeof(frame)) == 0);
}

static std::string read_file(const fs::path& path) {
    std::ifstream stream(path);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

static void check_lua() {
    const auto mods = root / "mods";
    for (auto name : {"alpha", "beta", "syntax", "runtime", "metadata", "missing", "files"}) {
        fs::create_directories(mods / name);
        std::ofstream(mods / name / "metadata.json") << R"({"mod_name":"Example"})";
    }
    fs::create_directory(mods / "files/override");
    std::ofstream(mods / "files/override/test.dat") << "data";
    std::ofstream(mods / "missing/metadata.json") << R"({"entry":"absent.lua"})";
    std::ofstream(mods / "metadata/metadata.json") << "{";
    std::ofstream(mods / "syntax/main.lua") << "local =";
    std::ofstream(mods / "runtime/main.lua") << "error('bad entry')";
    std::ofstream(mods / "beta/main.lua") << "print('beta only')";
    std::ofstream(mods / "alpha/test.mesh") << "version: 1.10\nverts: 1\nv 0 0 0\n";
    fs::create_directories(mods / "alpha/music");
    std::ofstream(mods / "alpha/music/01_track_one.mp3") << "fake";
    std::ofstream(mods / "alpha/music/02_track_two.flac") << "fake";
    std::ofstream(mods / "alpha/music/ignore_me.txt") << "note";
    std::ofstream(mods / "alpha/main.lua") << R"lua(
        assert(mc3.version == '0.1.34' and mc3.car.get_scale().x == 1)
        assert(mc3.mod.load_saves() == nil)
        assert(mc3.mod.save_saves('{"shuffle":true}'))
        assert(mc3.mod.load_saves() == '{"shuffle":true}')
        assert(mc3.mod.save_data('progress'))
        assert(mc3.mod.load_data() == 'progress')
        assert(mc3.mod.load_saves() == '{"shuffle":true}')
        assert(mc3.car.set_scale(-1, 2, 500))
        local s = mc3.car.get_scale()
        assert(math.abs(s.x - 0.01) < 0.00001 and s.y == 2 and s.z == 100)
        assert(not mc3.car.set_scale(1, 0/0, 1) and mc3.car.get_scale().y == 2)
        mc3.car.reset_scale()
        assert(mc3.car.get_scale().z == 1)
        mc3.warn('warning', 23)
        mc3.error('custom error')
        assert(not mc3.world.load_mesh('missing.mesh'))
        assert(not mc3.world.load_mesh('../test.mesh'))
        mc3.on('init', function()
            local id = assert(mc3.world.load_mesh('test.mesh'))
            assert(mc3.car.register_vehicle({
                id='test-chopper', name='Test Chopper', class='Chopper', body_mesh=id
            }))
            assert(mc3.car.register_vehicle({
                id='test-sport-bike', name='Test Sport Bike', class='SportBike',
                physics='vp_ninja_03', body_mesh=id
            }))
            assert(mc3.car.register_vehicle({
                id='test-detailed-bike', name='Test Detailed Bike', class='SportBike',
                physics='vp_ninja_03', body_mesh=id, customization='appearance', paint_material=0,
                appearance={nos=true,options={{category='vinyls',id='stripe',material=0,color={255,64,0}}}},
                rider={mesh=id, x=0, y=0.8, z=0},
                details={
                    {id='headlamp', state='headlights', mesh=id, x=0, y=0.5, z=-1, emission=1.5},
                    {id='brake', state='brake_lights', mesh=id, x=0, y=0.5, z=1},
                    {id='custom', state='manual', mesh=id},
                    {id='exhaust', state='always', mesh=id, x=0, y=0.2, z=0.8},
                }
            }))
            assert(mc3.car.set_appearance('test-detailed-bike', {primary={r=.1,g=.2,b=.3}, vinyls='stripe', nos=2}))
            local appearance = assert(mc3.car.get_appearance('test-detailed-bike'))
            assert(math.abs(appearance.primary.r-.1)<1e-6 and appearance.nos==2 and appearance.options.vinyls=='stripe')
            assert(not mc3.car.set_appearance('test-detailed-bike', {vinyls='missing'}))
            assert(not mc3.car.set_appearance('test-detailed-bike', {vinyl='stripe'}))
            assert(not mc3.car.set_appearance('test-detailed-bike', {secondary={1,0,0}}))
            assert(not mc3.car.set_appearance('test-detailed-bike', {primary={1,2,0/0}}))
            assert(not mc3.car.set_appearance('test-detailed-bike', {nos=11}))
            assert(not mc3.car.set_appearance('test-detailed-bike', {vinyls='stripe',options={vinyls='stripe'}}))
            assert(mc3.car.get_appearance_options('test-detailed-bike')[1].installed)
            assert(mc3.car.set_appearance('test-detailed-bike', appearance))
            assert(mc3.car.reset_appearance('test-detailed-bike'))
            assert(mc3.car.get_appearance('test-detailed-bike').primary == nil)
            assert(not mc3.car.get_appearance_options('test-detailed-bike')[1].installed)
            assert(mc3.car.set_detail('test-detailed-bike', 'custom', true))
            assert(mc3.car.set_detail_position('test-detailed-bike', 'custom', 0.1, 0.2, 0.3))
            assert(mc3.car.set_exhaust_position('test-detailed-bike', 0.2, 0.1, 1.1))
            assert(not mc3.car.set_exhaust_position('missing-bike', 0, 0, 0))
            assert(not mc3.car.set_detail_position('test-detailed-bike', 'custom', 11, 0, 0))
            assert(not mc3.car.set_detail('test-detailed-bike', 'headlamp', true))
            assert(not mc3.car.set_detail('missing-bike', 'custom', true))
            assert(mc3.car.set_nitro_flame_position('test-detailed-bike', -0.02, 0.31, 0.66, 0, 0.25, 1))
            assert(mc3.car.set_nitro_flame_positions('test-detailed-bike', {
                {x=-0.1, y=0.2, z=0.8},
                {x=0.1, y=0.2, z=0.8, dx=0, dy=0, dz=1},
            }))
            assert(mc3.car.set_nitro_flame_positions('test-detailed-bike', {}))
            assert(not mc3.car.set_nitro_flame_position('test-detailed-bike', 11, 0, 0))
            assert(not mc3.car.set_nitro_flame_position('test-detailed-bike', 0, 0, 0, 0, 0, 0))
            assert(not mc3.car.set_nitro_flame_position('missing-bike', 0, 0, 0))
            assert(mc3.car.reset_nitro_flames('test-detailed-bike'))
            local ok_nf, _, nf_id = mc3.car.register_vehicle({
                id='test-nitro-bike', name='Test Nitro Bike', class='SportBike',
                physics='vp_ninja_03', body_mesh=id,
                nitro_flames={{x=0.0, y=0.35, z=0.9}},
            })
            assert(ok_nf and nf_id)
            assert(mc3.car.set_exhaust_position(nf_id, 0, 0, 0) == false)
            assert(mc3.car.set_nitro_flame_position(nf_id, -0.017, 0.312, 0.663))
            assert(mc3.car.reset_nitro_flames(nf_id))
            assert(mc3.car.set_bloom(nf_id, {power=0, threshold=0.8, intensity=0.5}))
            local bstate = mc3.car.get_bloom(nf_id)
            assert(bstate and bstate.active and not bstate.enabled and bstate.power == 0)
            assert(mc3.car.set_bloom(nf_id, {bloom={power=0.5, threshold=0.75, intensity=1.2}}))
            bstate = mc3.car.get_bloom(nf_id)
            assert(bstate and bstate.enabled and bstate.power == 0.5)
            assert(mc3.car.reset_bloom(nf_id))
            bstate = mc3.car.get_bloom(nf_id)
            assert(bstate and not bstate.active and bstate.enabled)
            assert(not mc3.car.get_bloom('missing-bike'))
            assert(not mc3.car.register_vehicle({
                id='test-bad-bloom', name='Bad bloom', class='SportBike', body_mesh=id,
                bloom={power=9}
            }))
            assert(not mc3.car.register_vehicle({
                id='test-bad-flame', name='Bad flame', class='SportBike', body_mesh=id,
                nitro_flames={{x=0, y=0, z=0, dx=0, dy=0, dz=0}}
            }))
            assert(not mc3.car.register_vehicle({
                id='test-bad-detail', name='Bad detail', class='SportBike', body_mesh=id,
                details={{id='bad', state='always', mesh=id, emission=5}}
            }))
            assert(not mc3.car.register_vehicle({
                id='test-unknown-bike', name='Test Unknown Bike', class='Bike', body_mesh=id
            }))
            assert(mc3.world.load_obj('test.obj'))
            local old = assert(mc3.world.spawn_mesh(id, 0, 0, 0, 0.01))
            assert(mc3.world.remove_mesh(old))
            assert(not mc3.world.spawn_mesh_scaled(id, 0, 0, 0, 1, math.huge, 1))
            local inst = assert(mc3.world.spawn_mesh_scaled(id, 0, 0, 0, 2, 3, 4))
            assert(mc3.world.set_mesh_scale(inst, 0.01, 1, 1))
            assert(not mc3.world.set_mesh_scale(inst, 1, 1, 0/0))
            assert(not mc3.world.set_mesh_scale(old, 1, 1, 1))
            assert(mc3.car.set_scale(2, 3, 4))
            local track_events = 0
            mc3.on('radio_track', function() track_events = track_events + 1 end)
            local r_nil, r_err = mc3.radio.set_folder('../music')
            assert(r_nil == nil and type(r_err) == 'string')
            local r_count = assert(mc3.radio.set_folder('music', {
                station = 'Midnight FM', shuffle = false, volume = 0.8,
                mute_native = true, hud_banner = false, intercept_controls = true
            }))
            assert(r_count == 2)
            local tracks = mc3.radio.tracks()
            assert(#tracks == 2 and tracks[1].title == '01 track one' and tracks[2].title == '02 track two')
            local rst = mc3.radio.state()
            assert(rst.active and rst.playing and not rst.paused)
            assert(rst.station_name == 'Midnight FM' and rst.track_count == 2 and rst.track_index == 1)
            assert(mc3.radio.next())
            assert(mc3.radio.state().track_index == 2)
            assert(mc3.radio.prev())
            assert(mc3.radio.state().track_index == 1)
            mc3.radio.pause()
            assert(mc3.radio.state().paused)
            mc3.radio.resume()
            assert(not mc3.radio.state().paused)
            mc3.radio.set_volume(1.25)
            mc3.radio.set_station_name('Tokyo Bay FM')
            assert(mc3.radio.state().station_name == 'Tokyo Bay FM')
            mc3.radio.stop()
            assert(not mc3.radio.state().playing)
            assert(mc3.radio.play(2) and mc3.radio.state().track_index == 2)
            mc3.radio.clear_tracks()
            assert(mc3.radio.state().track_count == 0 and not mc3.radio.state().active)
            assert(mc3.radio.add_track('music/01_track_one.mp3', 'Custom Song'))
            assert(mc3.radio.play(1) and mc3.radio.state().track_title == 'Custom Song')
            mc3.log('ready')
        end)
        mc3.menu.add_button('Check', function()
            mc3.menu.add_button('Second', function() end)
            error('button failure')
        end)
        mc3.on('tick', function() error('tick failure') end)
    )lua";
    Init();
    if (read_file(mods / "alpha.log").find("[INFO] ready") == std::string::npos) {
        std::fprintf(stderr, "%s", read_file(mods / "alpha.log").c_str());
        assert(false);
    }
    TriggerMainMenuButton(0);
    FireEvent("tick");
    {
        const float stereo[] = {1, -1, .5f, -.5f, .25f, -.25f};
        radio::QueueTestAudio(stereo, 3);
        radio::SetVolume(.5f);
        for (auto [volume, expected] : {std::pair{.4f,.2f}, {0.f,0.f}, {1.f,.125f}}) {
            std::memcpy(memory + 0x53f5e4, &volume, sizeof(float));
            radio::ConsumeTrackChangedForHudAndEvent(nullptr, memory);
            float mix[2]{};
            radio::MixInto(mix, 1, 2);
            assert(mix[0] == expected && mix[1] == -expected && radio::GetState().volume == .5f);
        }
    }
    assert(game::mods::radio::ShouldMuteNativeMusic());
    assert(game::mods::radio::ShouldInterceptControls());
    const auto alpha = read_file(mods / "alpha.log");
    for (auto message : {"[WARN] warning 23", "[ERROR] custom error", "mesh file not found",
                         "invalid relative path", "[INFO] ready", "button failure", "tick failure", "button clicked"}) {
        assert(alpha.find(message) != std::string::npos);
    }
    assert(alpha.find("beta only") == std::string::npos);
    assert(native_log.find("[MOD:alpha] ready") != std::string::npos);
    assert(read_file(mods / "beta.log").find("[INFO] beta only") != std::string::npos);
    assert(read_file(mods / "syntax.log").find("syntax error") != std::string::npos);
    assert(read_file(mods / "runtime.log").find("bad entry") != std::string::npos);
    assert(read_file(mods / "missing.log").find("absent.lua") != std::string::npos);
    assert(read_file(mods / "metadata.log").find("invalid metadata") != std::string::npos);
    assert(read_file(mods / "files.log").find("[ERROR]") == std::string::npos);
    assert(!ResolveAssetOverride({"test.dat"}).empty());
    assert(vehicle::GetScale().y == 3 && world::HasVisibleInstances());
    std::ofstream(mods / "alpha/.disabled") << "1";
    Reload();
    assert(vehicle::GetScale().y == 1 && !world::HasVisibleInstances());
    assert(read_file(mods / "alpha.log") == alpha);
    assert(vehicle::SetScale({3,2,1}));
    lua::Shutdown();
    assert(!game::mods::radio::ShouldMuteNativeMusic());
    assert(!game::mods::radio::ShouldInterceptControls());
    assert(vehicle::GetScale().x == 1);
    const auto beta = mods / "beta.log";
    fs::resize_file(beta, 1 << 20);
    WriteModLog((mods / "beta").string(), logx::Level::Info, "restart");
    assert(read_file(beta) == "[INFO] restart\n");
    WriteModLog((mods / "beta").string(), logx::Level::Warn, std::string(10000, 'x'));
    assert(fs::file_size(beta) < 8300 && read_file(beta).find("[truncated]") != std::string::npos);
}

X86_EXTERN_FUNC(sub_00139690);
X86_EXTERN_FUNC(sub_00139540);
X86_EXTERN_FUNC(sub_0014B9C0);
X86_EXTERN_FUNC(sub_001519D0);
X86_EXTERN_FUNC(sub_00146B90);
X86_EXTERN_FUNC(sub_00144AD0);
static int purchased, cleared;
static std::string display;
static std::string part_name, part_price, price_key, upgrade_message;
static uint32_t auto_upgrade, show_summary;
static std::array<uint32_t, 65> menu_status;
static std::array<std::string, 65> menu_prices;
static uint32_t menu_rows = 3;
X86_EXTERN_FUNC(sub_001395E0);
X86_EXTERN_FUNC(sub_00273300);
X86_EXTERN_FUNC(sub_00270AE0);
X86_FUNC(__imp__sub_001395E0) {
    display = game::safe_mem::ReadSanitizedCString(kernel::R32(ctx.esp + 8));
    if (kernel::R32(ctx.esp + 4) == 0x45B09C) part_name = display;
    if (kernel::R32(ctx.esp + 4) == 0x45A1D4) part_price = display;
    if (kernel::R32(ctx.esp + 4) == 0x45A214) upgrade_message = display;
    ctx.esp += 12;
}
X86_FUNC(__imp__sub_00273300) { kernel::W32(ctx.ecx + 4, 123); ctx.esp += 16; }
X86_FUNC(__imp__sub_00270AE0) { ctx.eax = kernel::R32(ctx.ecx + 4); ctx.esp += 4; }
static uint32_t status;
X86_FUNC(__imp__sub_00139690) {
    kernel::W32(ctx.esp + 4, 1);
    ctx.eax = 1;
    ctx.esp += 8;
}
X86_FUNC(__imp__sub_00139520) {
    const auto key = kernel::R32(ctx.esp + 4), value = kernel::R32(ctx.esp + 8);
    if (key == 0x45B0F4) auto_upgrade = value;
    else if (key == 0x45A1C8) show_summary = value;
    else {
        assert(key == 0x72000 && !value);
        ++cleared;
    }
    ctx.esp += 12;
}
X86_FUNC(__imp__sub_00139540) {
    const auto key = game::safe_mem::ReadSanitizedCString(kernel::R32(ctx.esp + 4));
    const auto value = kernel::R32(ctx.esp + 12);
    if (key.ends_with("Price")) {
        price_key = key;
        menu_prices.at(kernel::R32(ctx.esp + 8)) = game::safe_mem::ReadSanitizedCString(value);
    } else status = value;
    ctx.esp += 16;
}
X86_FUNC(__imp__sub_00139590) {
    const auto index = kernel::R32(ctx.esp + 8);
    assert(index < menu_status.size());
    menu_status[index] = kernel::R32(ctx.esp + 12);
    ctx.esp += 16;
}
X86_FUNC(__imp__sub_001395F0) { ctx.eax = menu_rows; ctx.esp += 8; }
X86_FUNC(__imp__sub_00139650) {
    kernel::W32(kernel::R32(ctx.esp + 12), kernel::R32(ctx.esp + 8) == 0 ? 0x71000 : 0x71040);
    ctx.eax = 1;
    ctx.esp += 16;
}
X86_FUNC(__imp__sub_0014B9C0) { ++purchased; ctx.esp += 4; }
X86_FUNC(__imp__sub_001519D0) { assert(false && "unexpected donor preview"); }
X86_FUNC(__imp__sub_00146B90) { assert(false && "unexpected donor performance upgrade"); }

X86_EXTERN_FUNC(sub_00128BE0);
X86_EXTERN_FUNC(sub_00128C20);

static void check_registered_nos() {
    constexpr uint32_t nitro = 0x88000, stock = 0x88100, other = 0x88200;
    kernel::W32(0x13200 + 0x180, nitro);
    kernel::W16(stock, 1);
    auto run = [&](auto fn, uint32_t target, int expected) {
        kernel::W32(target + 4, stock);
        kernel::W16(target + 0x0e, 1);
        kernel::W16(target + 0x10, 1);
        kernel::W16(target + 0x12, 0);
        X86Context call{};
        call.esp = kStack;
        call.ecx = target;
        fn(call, memory);
        assert(call.esp == kStack + 4 && kernel::R16(stock) == 1);
        for (auto offset : {0x0e, 0x10, 0x12}) assert(kernel::R16(target + offset) == expected);
    };
    cars::AppearanceState state;
    state.nos = 5;
    assert(cars::SetAppearance("racer", "a", state));
    for (auto fn : {sub_00128BE0, sub_00128C20}) {
        run(fn, nitro, 5);
        run(fn, other, 1);
        for (auto flag : {&race, &cruise, &replay}) {
            *flag = true;
            run(fn, nitro, 1);
            *flag = false;
        }
    }
    assert(cars::ResetAppearance("racer", "a"));
    run(sub_00128BE0, nitro, 1);
    kernel::W32(0x13200 + 0x180, 0);
}

static void write_appearance_fixture(const fs::path& dir) {
    std::ofstream(dir / "paint.bgra", std::ios::binary) << std::string(16, '\xff');
    std::ofstream(dir / "stripe.bgra", std::ios::binary) << std::string(16, '\x7f');
    std::ofstream(dir / "bad.bgra") << "bad";
    std::ofstream(dir / "parts.obj") << R"(
        v 0 0 0
        v 1 0 0
        v 0 1 0
        v 2 1 1
        vt .25 .25
        vt 1 0
        vt 0 1
        usemtl body
        f 1/-3 2/2 3/3
        usemtl trim
        f 1/1 2/2 3/3
        usemtl accent
        f 1 2 3
        g original
        f 1 2 3
        g kit
        f 4 2 3
        g wheel
        f 2 1 3
        g rim
        f 4 1 3
    )";
}

// The detail and performance movies close their choices before the native
// garage checks gotoinstallation. The selected rows remain in the movie.
static void close_catalog(X86Context ctx, uint32_t parent_depth) {
    const auto garage = ctx.ecx, depth = kernel::R32(garage + 0x448);
    assert(depth > parent_depth && depth < 6);
    sub_00144AD0(ctx, memory);
    assert(ctx.esp == kStack + 4);
    for (uint32_t i = parent_depth; i < depth; ++i) kernel::W32(garage + 0x474 + 4*i, 0);
    kernel::W32(garage + 0x448, parent_depth);
    const auto name = parent_depth ? (memory[garage + 0x774] == 3 ? "PowerUpgrade" : "VinylChoice") : "UpgradeTypes";
    std::strcpy(reinterpret_cast<char*>(memory + garage + 0x3E4), (std::string(name) + "Names").c_str());
    std::strcpy(reinterpret_cast<char*>(memory + garage + 0x416), (std::string(name) + "Status").c_str());
}

// Exercise the real catalog hooks with a movie large enough for every declared
// option. The actual row counts depend on the selected donor in the game.
static void check_external_catalog(const cars::GarageStatus& car, const X86Context& ctx) {
    std::vector<cars::AppearanceChoice> options;
    if (!cars::GetAppearanceOptions("racer", car.id, options)) return;
    const auto garage = ctx.ecx;
    constexpr uint32_t cash = 0x90000 + 0xACC;
    kernel::W32(0x557F0C, 0x8F000);
    kernel::W32(0x8F00C, 0x90000);
    kernel::W32(cash, 64000000);
    const std::map<std::string, std::pair<int, std::string>> lists = {
        {"wheels", {1,"Rims"}}, {"front_bumper", {1,"BodyUpgradeFrontBumper"}},
        {"rear_bumper", {1,"BodyUpgradeRearBumper"}}, {"skirt", {1,"BodyUpgradeSideSkirt"}},
        {"spoiler", {1,"BodyUpgradeSpoiler"}}, {"roof", {1,"BodyUpgradeChopTop"}},
        {"exhaust", {1,"BodyUpgradeExhaustTips"}}, {"body_kit", {1,"BodyUpgradeOneShotKit"}},
        {"hood", {1,"BodyUpgradeHoodStyle"}}, {"nitro", {3,"NitrousUpgrade"}},
        {"livery", {4,"ModernVinyl"}}, {"vinyls", {4,"FlamesVinyl"}}
    };
    auto catalog = [&](const std::string& category, unsigned row) {
        const auto& [shop, list] = lists.at(category);
        memory[garage + 0x774] = shop;
        const unsigned depth = shop == 4 ? 3 : 2;
        kernel::W32(garage + 0x448, depth);
        for (unsigned i = 0; i < depth; ++i) {
            const auto parent = i == 0 ? (shop == 4 ? 4 : 1) : (shop == 3 ? 7 : i);
            kernel::W32(garage + 0x474 + i*4, parent);
            kernel::W32(garage + 0x48C + i*4, parent);
        }
        kernel::W32(garage + 0x474 + depth*4, 0);
        kernel::W32(garage + 0x48C + depth*4, row);
        std::strcpy(reinterpret_cast<char*>(memory + garage + 0x3E4), (list + "Names").c_str());
        std::strcpy(reinterpret_cast<char*>(memory + garage + 0x416), (list + "Status").c_str());
        auto c = ctx;
        menu_status = {};
        if (shop == 3) sub_00146B90(c, memory);
        else sub_001519D0(c, memory);
        assert(c.esp == kStack + 4 && (menu_status.at(row-1) == 1 || menu_status.at(row-1) == 2));
        assert(price_key == list + "Price" && menu_prices.at(row-1) == part_price);
    };
    auto purchase = [&] {
        close_catalog(ctx, memory[garage + 0x774] == 1 ? 0 : 1);
        auto c = ctx;
        c.ecx = kernel::R32(garage + 0x18);
        kernel::W32(kStack, 0x1533C9);
        kernel::W32(kStack + 4, 0x72000);
        sub_00139690(c, memory);
        assert(c.eax && c.esp == kStack + 8);
    };
    auto draw = [&] {
        auto c = ctx;
        c.ecx = kModel;
        kernel::W32(kStack + 4, 0x100);
        assert(cars::Draw(c, memory));
    };
    cars::AppearanceState initial, state;
    assert(cars::GetAppearance("racer", car.id, initial) && cars::ResetAppearance("racer", car.id));
    std::map<std::string, unsigned> rows;
    std::map<std::string, std::string> selected;
    unsigned total = 0;
    menu_rows = menu_status.size();
    for (const auto& item : options) {
        if (item.stock || !lists.contains(item.category)) continue;
        catalog(item.category, 1 + ++rows[item.category]);
        assert(part_name == item.name && part_price == "$" + std::to_string(item.price) + ".00");
        draw();
        assert(cars::GetAppearance("racer", car.id, state) && state.selections == selected);
        const auto funds = kernel::R32(cash);
        purchase();
        assert(kernel::R32(cash) == funds - item.price);
        selected[item.category] = item.id;
        ++total;
    }
    Reload();
    cars::SyncGarage(ctx, memory);
    assert(cars::GetAppearance("racer", car.id, state) && state.selections == selected);
    draw();
    for (const auto& [category, id] : selected) {
        catalog(category, 1);
        purchase();
    }
    assert(cars::GetAppearance("racer", car.id, state) && state.selections.empty() && !state.nos);
    kernel::W32(garage + 0x448, 0);
    memory[garage + 0x774] = 5;
    menu_rows = 3;
    assert(cars::SetAppearance("racer", car.id, initial));
    std::printf("%s: owned slot %u, %u purchases in %zu garage lists, reload and stock reset passed\n",
                car.name.c_str(), car.slot, total, selected.size());
}

static void check_cars(const fs::path& external = {}) {
    purchased = cleared = 0;
    parts.clear();
    draw_ready = false;
    constexpr uint32_t owned = 0x53F810, count = owned - 4, stride = 0x108, showroom = 0x541700;
    constexpr uint32_t garage = 0x62000, data = 0x67000, local = 0x69000, paint = 0x80000;
    const auto mods = root / "mods";
    const auto dir = mods / "racer";
    constexpr uint32_t app = 0x17000;
    kernel::W32(0x557ED0, app);
    fs::create_directories(dir);
    if (external.empty()) {
        write_appearance_fixture(dir);
        std::ofstream(dir / "lamp.obj") << "v 0 0 0\nv .1 0 0\nv 0 .1 0\nf 1 2 3\n";
        std::ofstream(dir / "metadata.json") << R"({"mod_name":"Two racers"})";
        std::ofstream(dir / "car.mesh") << "version: 1.10\nverts: 1\nv 1 -0.5 0\nmtl #0 {\ndiffuse: 1 0 0\n}\n";
        std::ofstream(dir / "main.lua") << R"(
            local mesh = assert(mc3.world.load_mesh('car.mesh'))
            local add = mc3.car.register_vehicle
            local car = {id='a', name='Racer A', class='Exotic', customization='appearance', paint_material=0,
                appearance={nos=true,options={{category='vinyls', id='manufacturer', material=0, color={r=.2,g=.4,b=.8}}}},
                body_mesh=mesh, wheels={{mesh=mesh, x=0.6, y=0.35, z=-1.5, radius=0.35, steer=true}},
                rider={mesh=mesh, x=0, y=0.8, z=0,
                       animation={lean=0.3, turn=0.1, tuck=0.1, brake=0.12}},
                details={
            {id='headlamp', state='headlights', mesh=mesh, x=0, y=0.5, z=-1, emission=1.5},
            {id='brake', state='brake_lights', mesh=mesh, x=0, y=0.5, z=1},
            {id='custom', state='manual', mesh=mesh},
            {id='exhaust', state='always', mesh=mesh, x=0, y=0.2, z=0.8}
        }}
            local ok, err, id = add(car)
            assert(ok and not err and id == 102)
            assert(mc3.car.set_component(id,{id='patch',obj='lamp.obj',state='manual',color={255,64,0}}))
            assert(mc3.car.set_detail(id,'patch',true) and mc3.car.set_detail_position(id,'patch',1,2,3))
            for _,bad in ipairs({{id='patch',obj='../bad.obj'},{id='patch',obj='lamp.obj',scale=0},
                {id='patch',obj='lamp.obj',x=0/0},{id='patch',obj='lamp.obj',state='wrong'},
                {id='patch',obj='lamp.obj',enabled=1},{id='patch',obj='lamp.obj',color={1,0/0,0}}}) do
                local ok,why=mc3.car.set_component(id,bad)
                assert(not ok and type(why)=='string' and #why>0)
            end
            assert(mc3.car.remove_component('a','patch') and not mc3.car.remove_component('a','patch'))
            assert(mc3.car.set_detail('a', 'custom', true))
            assert(mc3.car.set_detail_position('a', 'custom', 0.1, 0.2, 0.3))
            assert(mc3.car.set_exhaust_position('a', 0, 0.1, 1.2))
            assert(not mc3.car.set_detail('a', 'headlamp', true))
            assert(not mc3.car.set_detail('missing', 'custom', true))
            mc3.world.clear_meshes()
            assert(not add(car))
            car.id='b'
            car.name='Racer B'
            car.rider=nil
            car.details=nil
            car.physics='vp_test'
            car.wheels[1].radius=0/0
            assert(not add(car))
            car.wheels[1].radius=0.35
            car.paint_material=1
            assert(not add(car))
            car.paint_material=0
            car.body_mesh=0
            assert(not add(car))
            car.body_mesh=mesh
            car.wheels[1].x=0.9
            local success, _, second = add(car)
            assert(success and second == 103)
            assert(add({id='c', name='Racer C', class='Exotic', body_mesh=mesh}))
            assert(not mc3.car.get_appearance_options('c') and not mc3.car.set_appearance('c', {}))
            local d = {id='d', name='Racer D', class='Exotic', customization='appearance', obj='parts.obj',
                paint_name='body', wheels={{groups='wheel', x=1, y=.5, z=0, radius=.5, steer=true}},
                appearance={nos=true, secondary_name='trim', tertiary_name='accent'}}
            local function reject(options)
                d.appearance.options = options
                local valid, reason = add(d)
                assert(not valid and reason)
            end
            reject({{category='roof', id='bad', groups='kit missing'}})
            reject({{category='roof', id='bad', groups='wheel'}})
            reject({{category='wheels', id='bad', groups='kit rim'}})
            reject({{category='livery', id='bad', material_name='body', texture='bad.bgra'}})
            reject({{category='livery', id='bad', material_name='accent', texture='paint.bgra'}})
            reject({{category='livery', id='bad', material_name='missing', texture='paint.bgra'}})
            reject({{category='livery', id='bad', material_name='body', texture='../paint.bgra'}})
            reject({{category='nitro', id='bad', bottles=11}})
            reject({{category='roof', id='one', stock=true}, {category='roof', id='two', stock=true}})
            reject({[3]={category='roof', id='bad', groups='kit'}})
            for _,maps in ipairs({false, {'paint.bgra'}, {trim=3}, {missing='paint.bgra'},
                               {trim='../paint.bgra'}, {trim='bad.bgra'}, {accent='paint.bgra'}}) do
                d.appearance.textures = maps
                reject({})
            end
            assert(not add({id='no-obj',name='No OBJ',class='Tuner',body_mesh=mesh,customization='appearance',
                            appearance={textures={body='paint.bgra'}}}))
            d.appearance.textures = {trim='paint.bgra'}
            d.appearance.options = {
                {category='livery',id='race',price=100,material_name='body',texture='paint.bgra'},
                {category='vinyls',id='stripe',material_name='body',texture='stripe.bgra'},
                {category='spoiler',id='base',stock=true,groups='original'},
                {category='spoiler',id='sport',name='Sport wing',price=250,groups='kit'},
                {category='wheels',id='alloy',groups='rim',material_name='accent',color={0,255,0}},
                {category='nitro',id='twin',bottles=2}
            }
            assert(add(d))
            local garage = assert(mc3.car.get_garage_status('d'))
            assert(garage.class=='Exotic' and garage.id=='d' and garage.name=='Racer D' and garage.vehicle_id==105)
            assert(mc3.car.get_garage_status(105).id=='d' and not mc3.car.get_garage_status('absent'))
            assert(not add(d))
            mc3.world.clear_meshes()
            local choices = mc3.car.get_appearance_options('d')
            assert(#choices==6 and choices[3].stock and choices[4].price==250 and choices[6].bottles==2)
            assert(mc3.car.set_appearance('d', {nitro='twin',spoiler='base'}))
            local state = mc3.car.get_appearance('d')
            assert(state.nos==2 and not state.options.spoiler and state.options.nitro=='twin')
            assert(mc3.car.reset_appearance('d'))
            assert(not add({id='bad-rider-motion', name='Bad Rider Motion', class='SportBike',
                body_mesh=mesh, rider={mesh=mesh, animation={lean=0.8}}}))
        )";
    } else {
        fs::copy(external, dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    }
    Reload();
    assert(cars::HasVehicles());
    cars::AppearanceState loaded_appearance;
    if (external.empty()) {
        cars::AppearanceState appearance;
        appearance.has_primary = true;
        appearance.primary = {0.11f, 0.22f, 0.33f};
        appearance.selections["vinyls"] = "manufacturer";
        appearance.nos = 3;
        assert(cars::SetAppearance("racer", "a", appearance));
        assert(cars::GetAppearance("racer", "a", loaded_appearance));
        assert(loaded_appearance.has_primary && loaded_appearance.primary[1] == 0.22f &&
               loaded_appearance.selections["vinyls"] == "manufacturer" && loaded_appearance.nos == 3);
        fs::path record;
        for (const auto& file : fs::directory_iterator(dir)) {
            if (file.path().filename().string().starts_with("appearance-")) record = file.path();
        }
        assert(!record.empty());
        const auto saved = read_file(record);
        const auto temp = dir / ("." + record.filename().string() + ".tmp");
        fs::create_directory(temp);
        appearance.nos = 8;
        assert(!cars::SetAppearance("racer", "a", appearance));
        assert(read_file(record) == saved && cars::GetAppearance("racer", "a", loaded_appearance));
        assert(loaded_appearance.nos == 3);
        fs::remove(temp);
        fs::rename(record, temp);
        fs::create_directory(record);
        assert(!cars::ResetAppearance("racer", "a") && fs::is_directory(record));
        fs::remove(record);
        fs::rename(temp, record);
    }
    cars::GarageStatus info;
    auto inspect = [&] {
        assert(cars::GetGarageStatus("racer", "102", info));
        return std::string_view(info.status);
    };
    assert(!cars::GetGarageStatus("other-mod", "102", info));
    inspect();
    const int stock_count = external.empty() ? 3 : 4;
    const int added = external.empty() ? 4 : 1;
    // Use the registered class and optional physics key even for modular or generated Lua.
    const std::string external_model = info.physics.empty() ? "vp_fixture" : info.physics;
    auto put = [](uint32_t p, const char* value) { std::strcpy(reinterpret_cast<char*>(memory+p), value); };
    const uint32_t table = 0x55000;
    kernel::W32(0x557EB0, table);
    kernel::W16(0x557EB4, stock_count);
    for (int i = 0; i < stock_count; ++i) {
        kernel::W32(table + 40*i, 0x57000 + i*64);
        const uint32_t type = i == 3 ? info.type : external.empty() ? (i == 0 ? 4 : i == 1 ? 2 : 6) : (info.type+1)%7;
        const char* model = i == 0 ? "vp_muscle" : i == 1 ? "vp_test" :
                            i == 2 ? "vp_ninja_03" : external_model.c_str();
        kernel::W32(table + 40*i + 8, type);
        put(0x57000+i*64, model);
        put(showroom + i*stride + 0xE3, model);
        kernel::W32(showroom + i*stride + 4, i);
    }
    std::memcpy(memory+owned, memory+showroom+stride, stride);
    put(owned + 0xF9, "My car");
    memory[count+1] = 0;
    X86Context ctx{};
    ctx.esp = kStack;
    ctx.ecx = garage;
    const auto sync = [&] { cars::SyncGarage(ctx, memory); assert(ctx.esp == kStack && ctx.ecx == garage); };
    memory[count] = 0;
    sync();
    assert(!memory[count] && inspect()=="pending" && !info.slot && !info.selected);
    memory[count] = 1;
    kernel::W32(table + 40*(external.empty() ? 1 : 3) + 0x18, 1);
    assert(inspect()=="no_donor");
    kernel::W32(table + 40*(external.empty() ? 1 : 3) + 0x18, 0);
    memory[count] = 30;
    kernel::W32(showroom, 0xaabbccdd);
    sync();
    assert(memory[count] == 30 && kernel::R32(showroom) == 0xaabbccdd && inspect()=="full");
    memory[count] = 1;
    sync(); sync();
    const auto custom = owned + stride;
    assert(memory[count] == 1 + added && !memory[count+1] && cars::IsRegisteredCar(custom));
    assert(!cars::IsRegisteredCar(owned) && !cars::IsRegisteredCar(showroom + stride));
    const uint32_t expected_donor = external.empty() ? 1 : 3;
    const char* expected_model = external.empty() ? "vp_test" : external_model.c_str();
    assert(inspect()=="owned" && info.slot==2 && !info.selected && info.physics==expected_model);
    assert(kernel::R32(custom + 4) == expected_donor && memory[custom + 0xE2] == 1);
    assert(std::strcmp(reinterpret_cast<char*>(memory+custom+0xE3), expected_model) == 0);
    assert(!cars::IgnoreOwnershipComparison(owned + 0xE3));
    assert(cars::IgnoreOwnershipComparison(custom + 0xE3));
    if (added >= 2) assert(kernel::R32(custom+0xF5) != kernel::R32(custom+stride+0xF5));
    assert(cars::CurrentVehicleId() == 1);
    memory[count+1] = 1;
    assert(cars::CurrentVehicleId() == 102 && inspect()=="owned" && info.selected);
    if (added >= 2) {
        memory[count+1] = 2;
        assert(cars::CurrentVehicleId() == 103);
    }
    if (added >= 3) {
        memory[count+1] = 3;
        assert(cars::CurrentVehicleId() == 104);
    }
    memory[custom + 0x40] = 255;
    memory[custom + 0x41] = 88;
    memory[count+1] = 1;
    auto native_copy = [&](uint32_t dst, uint32_t src, auto fn) {
        X86Context c{}; c.esp = kStack; c.ecx = dst;
        kernel::W32(kStack, 0); kernel::W32(kStack+4,src);
        fn(c,memory); assert(c.esp==kStack+8 && c.eax==dst);
    };
    native_copy(0x130000,0x53F308,__imp__sub_0026BD10);
    std::memset(memory+0x53F308,0,0x18340);
    native_copy(0x53F308,0x130000,__imp__sub_0026BD10);
    native_copy(0x200000,custom,sub_00272010);
    assert(cars::IsRegisteredCar(0x200000) && memory[0x200041]==88 &&
           kernel::R32(0x200004) == expected_donor);
    native_copy(0x200000,owned,sub_00272010);
    assert(!cars::IsRegisteredCar(0x200000));
    lua::Shutdown();
    sync();
    assert(memory[count] == 1 + added && memory[count+1] == 1);
    Reload(); sync();
    if (external.empty()) {
        loaded_appearance = {};
        assert(cars::GetAppearance("racer", "a", loaded_appearance));
        assert(loaded_appearance.has_primary && loaded_appearance.primary[0] == 0.11f &&
               loaded_appearance.selections["vinyls"] == "manufacturer" && loaded_appearance.nos == 3);
        assert(!cars::ResetAppearance("other", "a"));
        assert(cars::ResetAppearance("racer", "102"));
    }
    assert(memory[custom + 0x41] == 88 && memory[count+1] == 1 && memory[count] == 1 + added);
    X86Context sale{};
    sale.esp = kStack; sale.ecx = 0x53F308;
    kernel::W32(kStack, 0x14E5EE); kernel::W32(kStack+4, 1);
    sub_0026BB80(sale, memory);
    assert(sale.esp == kStack + 8 && memory[count] == 1 + added);
    kernel::W32(0x50F12C, garage);
    kernel::W32(garage + 0x18, 0x68000);
    kernel::W32(garage + 0x714, 0x13000);
    kernel::W32(garage + 0x71C, data);
    kernel::W32(garage + 0x490, 2);
    memory[garage + 0x731] = 1;
    native_copy(data,custom,sub_00272010);
    X86Context label = ctx;
    label.ecx = 0x68000;
    kernel::W32(kStack, 0x14E674);
    kernel::W32(kStack + 8, custom + 0xF9);
    sub_001395E0(label, memory);
    assert(label.esp == kStack + 12);
    if (external.empty()) assert(display == "Racer A");
    else assert(display == info.name);
    for (auto pc : {0x142A91, 0x14390C, 0x1559CC}) {
        auto lookup = ctx;
        lookup.ecx = custom;
        kernel::W32(kStack, pc);
        sub_00270AE0(lookup, memory);
        const uint32_t expected = pc == 0x1559CC ? expected_donor : ~0u;
        if (lookup.esp != kStack + 4 || lookup.eax != expected) {
            std::fprintf(stderr, "car lookup mismatch: pc=%08x eax=%08x expected=%08x esp=%08x\n",
                         pc, lookup.eax, expected, lookup.esp);
        }
        assert(lookup.esp == kStack + 4 && lookup.eax == expected);
    }
    if (external.empty()) {
        auto unlock = ctx;
        unlock.ecx = 0x5499F8 + 0x1BC;
        kernel::W32(unlock.ecx + 4, 42);
        kernel::W32(kStack, 0x14BBB7);
        sub_00273300(unlock, memory);
        assert(unlock.esp == kStack+16 && kernel::R32(unlock.ecx+4) == 42);
        kernel::W32(garage + 0x71C, owned);
        unlock.esp = kStack;
        sub_00273300(unlock, memory);
        assert(kernel::R32(unlock.ecx+4) == 123);
        kernel::W32(garage + 0x71C, data);
        auto request = [&](uint32_t pc) {
            X86Context c{}; c.ecx = 0x68000; c.esp = kStack;
            kernel::W32(kStack,pc); kernel::W32(kStack+4,0x72000);
            sub_00139690(c,memory);
            assert(c.esp == kStack+8);
            return c.eax;
        };
        for (auto pc : {0x14E341, 0x14E417, 0x14E46D, 0x14E4B7}) assert(request(pc)==0);
        assert(cleared == 4 && request(0x1234) == 1);
        kernel::W32(garage+0x1B0,0x56); kernel::W32(garage+0x1B4,0x59);
        assert(request(0x14EBD9)==0);
        kernel::W32(garage+0x1B4,0x5A);
        assert(request(0x14EBD9)==1);
        auto choice = [&](const char* key, uint32_t index) {
            X86Context c{}; c.ecx = 0x68000; c.esp = kStack;
            put(0x72000,key); kernel::W32(kStack+4,0x72000);
            kernel::W32(kStack+8,index); kernel::W32(kStack+12,0x44b600);
            sub_00139540(c,memory);
            assert(c.esp == kStack+16);
            return status;
        };
        for (int i=0;i<4;++i) assert(choice("ShopStatus",i)==(i==1 || i==3 ? 0x44b600 : 0x4582f8));
        memory[garage+0x774] = 2;
        put(0x71000,"Paint"); put(0x71040,"Rim color");
        assert(choice("UpgradeTypesStatus",0)==0x44b600 && choice("UpgradeTypesStatus",1)==0x4582f8);
        put(garage+0x1C8,"Rim color");
        auto buy = ctx;
        sub_0014B9C0(buy,memory);
        assert(!purchased && buy.esp == kStack+4);
        put(garage+0x1C8,"Paint");
        buy = ctx; sub_0014B9C0(buy,memory);
        assert(purchased == 1 && buy.esp == kStack+4);

        constexpr uint32_t cash = 0x90000 + 0xACC, donor = 0x5499F8 + 0x1BC;
        kernel::W32(0x557F0C, 0x8F000);
        kernel::W32(0x8F00C, 0x90000);
        kernel::W32(cash, 400);
        kernel::W32(donor + 4, 35000);
        kernel::W32(app + 4, 5);
        native_copy(data, custom + 3 * stride, sub_00272010);
        memory[garage + 0x731] = 4;
        for (int i = 0; i < 4; ++i) assert(choice("ShopStatus", i) == 0x44b600);
        kernel::W32(garage + 0x490, 1);
        kernel::W32(garage + 0x1B4, 0x59);
        assert(request(0x14EBD9) == 1);
        auto catalog = [&](int shop, const std::string& list, int row) {
            memory[garage + 0x774] = shop;
            kernel::W32(garage + 0x448, 2);
            kernel::W32(garage + 0x494, row);
            put(garage + 0x3E4, (list + "Names").c_str());
            put(garage + 0x416, (list + "Status").c_str());
            auto c = ctx;
            menu_status = {};
            if (shop == 3) sub_00146B90(c, memory);
            else sub_001519D0(c, memory);
            assert(c.esp == kStack + 4);
        };
        put(0x71000, "Spoiler"); put(0x71040, "Tail Lights");
        catalog(1, "BodyUpgrade", 1);
        assert(menu_status[0] == 1 && menu_status[1] == 5);
        catalog(1, "BodyUpgradeSpoiler", 2);
        assert(menu_status[0] == 4 && menu_status[1] == 2 && menu_status[2] == 5);
        assert(part_name == "Sport wing" && part_price == "$250.00");
        const Matrix34 parked{1,0,0, 0,1,0, 0,0,1, 10,20,30};
        std::memcpy(memory + kModel + 0x98, parked.data(), sizeof(parked));
        auto preview_wing = [&] {
            auto render = ctx;
            render.ecx = kModel;
            kernel::W32(kStack + 4, 0x100);
            car_batches.clear();
            capture_car = true;
            assert(cars::Draw(render, memory) && car_batches.size() == 5);
            capture_car = false;
            return car_batches[3].x;
        };
        assert(preview_wing() == 2);
        catalog(1, "BodyUpgrade", 1);
        assert(preview_wing() == 0);
        catalog(1, "BodyUpgradeSpoiler", 2);
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && loaded_appearance.selections.empty());
        assert(request(0x152789) == 0 && kernel::R32(cash) == 400);
        kernel::W32(garage + 0x494, 3);
        assert(request(0x1533C9) == 0);
        kernel::W32(garage + 0x494, 2);
        memory[garage + 0x731] = 1;
        assert(request(0x1533C9) == 0);
        memory[garage + 0x731] = 4;
        race = true;
        assert(request(0x1533C9) == 0);
        race = false;
        kernel::W32(cash, 249);
        assert(!request(0x1533C9) && kernel::R32(cash) == 249);
        kernel::W32(cash, 400);
        const auto save = dir / ("appearance-" + std::to_string(kernel::R32(data + 0xF5)) + ".dat");
        fs::create_directory(save);
        assert(!request(0x1533C9) && kernel::R32(cash) == 400);
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && loaded_appearance.selections.empty());
        fs::remove(save);
        assert(request(0x1533C9) && request(0x1533C9) && kernel::R32(cash) == 150);
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && loaded_appearance.selections.at("spoiler") == "sport");
        buy = ctx; sub_0014B9C0(buy, memory);
        assert(purchased == 1 && buy.esp == kStack + 4);
        catalog(1, "BodyUpgradeSpoiler", 1);
        assert(menu_status[0] == 1 && menu_status[1] == 4 && part_name == "base");
        assert(request(0x1533C9) && !fs::exists(save));
        zero_cost = true;
        catalog(1, "BodyUpgradeSpoiler", 2);
        assert(request(0x1533C9) && kernel::R32(cash) == 150 && part_price == "$0.00");
        zero_cost = false;
        // Auto Upgrade bypasses the status array and waits for a summary.
        memory[garage + 0x774] = 3;
        kernel::W32(garage + 0x448, 0);
        put(garage + 0x1C8, "autoupgrade");
        put(garage + 0x3E4, "UpgradeTypesNames");
        put(garage + 0x416, "UpgradeTypesStatus");
        put(0x71000, "Power_Engine"); put(0x71040, "autoupgrade");
        auto_upgrade = 1;
        auto perf = ctx;
        sub_00146B90(perf, memory);
        assert(perf.esp == kStack + 4 && !auto_upgrade && show_summary == 2 && !upgrade_message.empty());
        assert(menu_status[0] == 1 && menu_status[1] == 5 && !request(0x1533C9));
        assert(kernel::R32(cash) == 150 && kernel::R32(donor + 4) == 35000);
        put(garage + 0x1C8, "Power_Engine");
        put(0x71000, "Nitrous_Level"); put(0x71040, "Engine_Upgrade");
        catalog(3, "PowerUpgrade", 1);
        assert(menu_status[0] == 1 && menu_status[1] == 5);
        kernel::W32(garage + 0x474, 1); kernel::W32(garage + 0x478, 7);
        kernel::W32(garage + 0x48C, 1); kernel::W32(garage + 0x490, 7);
        catalog(3, "NitrousUpgrade", 2);
        close_catalog(ctx, 1);
        assert(request(0x1533C9));
        put(0x71000, "Modern"); put(0x71040, "Flames");
        catalog(4, "VinylUpgrades", 1);
        assert(menu_status[0] == 1 && menu_status[1] == 1);
        kernel::W32(garage + 0x474, 4); kernel::W32(garage + 0x478, 1);
        kernel::W32(garage + 0x48C, 4); kernel::W32(garage + 0x490, 1);
        catalog(4, "ModernVinyl", 2);
        assert(menu_status[1] == 2 && price_key == "ModernVinylPrice" && menu_prices[1] == "$100.00");
        close_catalog(ctx, 1);
        kernel::W32(garage + 0x494, 1);
        assert(!request(0x1533C9));
        kernel::W32(garage + 0x494, 2);
        kernel::W32(garage + 0x490, 2);
        assert(!request(0x1533C9));
        kernel::W32(garage + 0x490, 1);
        memory[garage + 0x774] = 3;
        assert(!request(0x1533C9));
        memory[garage + 0x774] = 4;
        assert(!request(0x152789) && kernel::R32(cash) == 150);
        assert(request(0x1533C9) && request(0x1533C9) && kernel::R32(cash) == 50);
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && loaded_appearance.selections.at("livery") == "race");
        catalog(4, "ModernVinyl", 2);
        assert(menu_status[1] == 4 && menu_prices[1] == "$0.00");
        catalog(4, "FullBodyVinyl", 1);
        close_catalog(ctx, 1);
        catalog(4, "VinylChoice", 1); // Back, without OK, expires the preview.
        assert(!request(0x1533C9) && kernel::R32(cash) == 50);
        catalog(4, "ManufacturerVinyl", 2);
        assert(request(0x1533C9));
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && loaded_appearance.nos == 2 &&
               loaded_appearance.selections.at("vinyls") == "stripe" && loaded_appearance.selections.at("spoiler") == "sport" &&
               loaded_appearance.selections.at("livery") == "race");
        loaded_appearance.has_primary = true;
        assert(cars::SetAppearance("racer", "d", loaded_appearance));
        memory[garage + 0x774] = 2;
        put(garage + 0x1C8, "Paint"); put(garage + 0x1F0, "Gloss");
        assert(request(0x153400));
        assert(cars::GetAppearance("racer", "d", loaded_appearance) && !loaded_appearance.has_primary &&
               loaded_appearance.nos == 2 && loaded_appearance.selections.at("spoiler") == "sport");
        for (auto pc : {0x1532CE, 0x153385, 0x153390}) {
            unlock.esp = kStack;
            kernel::W32(kStack, pc);
            sub_00273300(unlock, memory);
            assert(unlock.esp == kStack + 16 && kernel::R32(donor + 4) == 35000);
        }
        assert(cars::ResetAppearance("racer", "d"));
        memory[garage + 0x731] = 1;
        memory[garage + 0x774] = 5;
        kernel::W32(garage + 0x448, 0);
        native_copy(data, custom, sub_00272010);
        std::puts("Garage categories, installation, stock reset, funds and donor isolation passed");
    }
    auto& ui = game::Telemetry().ui_context;
    ui.store(static_cast<uint8_t>(game::UiContext::Garage));
    kernel::W32(app + 4, 5);
    if (!external.empty()) {
        kernel::W32(garage + 0x720, data);
        kernel::W32(garage + 0x72C, 1);
    }
    kernel::W32(kModel+0x2E8,paint);
    float rgb[] = {0.25f,0.1f,0.9f};
    std::memcpy(memory+paint+0x1254,rgb,sizeof(rgb));
    const Matrix34 frame{1,0,0, 0,1,0, 0,0,1, 10,20,30};
    std::memcpy(memory+kModel+0x98,frame.data(),sizeof(frame));
    kernel::W32(kStack+4,0x100);
    X86Context render = ctx; render.ecx = kModel;
    draw_ready = false;
    if (external.empty()) draw(false);
    draw_ready = true;
    if (!external.empty()) check_external_catalog(info, ctx);
    triangles = 0;
    for (const auto pass : {0x80u, 4u, 0x200u}) {
        kernel::W32(kStack + 4, pass);
        render.esp = kStack;
        const auto before = triangles;
        vehicle::DrawCarModel(render, memory);
        assert(render.esp == kStack + 8 && triangles == before);
    }
    kernel::W32(kStack + 4, 0x100);
    render.esp = kStack;
    vehicle::DrawCarModel(render,memory);
    assert(render.esp == kStack + 8);
    if (!external.empty()) {
        assert(triangles > 0);
        std::printf("Submitted %zu triangles per car draw\n", triangles);
        native_copy(local,data,sub_00272010);
        kernel::W32(kStack+4,0x100);
        kernel::W32(0x12010,local);
        kernel::W32(app + 4, 2);
        kernel::W32(0x53F2D4, 2);
        ui.store(static_cast<uint8_t>(game::UiContext::MainMenu));
        render.esp=kStack;
        const auto first_count=triangles;
        assert(cars::Draw(render,memory) && triangles==first_count*2);
    } else {
        assert(parts.size()==5);
        assert(parts[0].matrix == frame && parts[0].paint_material==(0));
        assert(parts[0].paint[2] == rgb[2] && parts[1].paint_material == -1);
        assert(std::abs(parts[2].matrix[10] - (frame[10] + 0.8f)) < 0.0001f);
        assert(parts[3].emission == 0.0f);
        assert(std::abs(parts[3].matrix[9] - 10.1f) < 0.0001f);
        assert(std::abs(parts[3].matrix[10] - 20.2f) < 0.0001f);
        assert(std::abs(parts[3].matrix[11] - 30.3f) < 0.0001f);
        assert(std::abs(parts[4].matrix[9] - 10.0f) < 0.0001f);
        assert(std::abs(parts[4].matrix[10] - 20.1f) < 0.0001f);
        assert(std::abs(parts[4].matrix[11] - 31.2f) < 0.0001f);
        native_copy(local, data, sub_00272010);
        kernel::W32(0x12010, local);
        kernel::W32(app + 4, 2);
        kernel::W32(0x53F2D4, 2);
        ui.store(static_cast<uint8_t>(game::UiContext::Gameplay));
        kernel::W32(0x13008, 0x13200);
        kernel::W32(0x1300C, 0x13100);
        memory[0x13100 + 0x132] = 1;
        float brake_input = 0.5f;
        std::memcpy(memory + 0x13200 + 0x74, &brake_input, sizeof(brake_input));
        kernel::W32(kStack + 4, 0x100);
        render.esp = kStack;
        game::Telemetry().steer_axis.store(1.0f);
        game::Telemetry().speed_kmh.store(120.0f);
        assert(cars::Draw(render, memory));
        assert(parts.size() == 7 && parts[3].emission == 1.5f);
        check_registered_nos();
        assert(std::abs(parts[2].matrix[0] - 1.0f) > 0.01f);
        assert(std::abs(parts[2].matrix[10] - 20.765f) < 0.002f);
        assert(std::abs(parts[2].matrix[11] - 29.9f) < 0.002f);
        game::Telemetry().steer_axis.store(0.0f);
        game::Telemetry().speed_kmh.store(0.0f);
        ui.store(static_cast<uint8_t>(game::UiContext::MainMenu));
        memory[0x13100 + 0x132] = 0;
        brake_input = 0.0f;
        std::memcpy(memory + 0x13200 + 0x74, &brake_input, sizeof(brake_input));
        ground_probe_enabled = true;
        ground_probe_y = 20.1f;
        ground_probe_calls = 0;
        kernel::W32(kStack + 4, 0x100);
        render.esp = kStack;
        assert(cars::Draw(render, memory));
        assert(ground_probe_calls == 1);
        assert(std::abs(parts[0].matrix[10] - 20.1f) < 0.0001f);
        assert(std::abs(parts[1].matrix[10] - 20.45f) < 0.0001f);
        ground_probe_y = 21.3f;
        ground_probe_calls = 0;
        assert(cars::Draw(render, memory));
        assert(ground_probe_calls == 1);
        assert(std::abs(parts[0].matrix[10] - 20.0f) < 0.0001f);
        ground_probe_enabled = false;
        kernel::W32(app + 4, 5);
        memory[data + 0x40] = 1;
        kernel::W32(0x509E1C, 0x84000);
        kernel::W32(0x84048, 0x85000);
        kernel::W32(0x84060, 2);
        float palette[] = {0.11f, 0.55f, 0.99f};
        std::memcpy(memory+0x85048+0x2C, palette, sizeof(palette));
        render.esp = kStack;
        assert(cars::Draw(render,memory) && parts.front().paint[1] == palette[1]);
        memory[data + 0x40] = 255;
        native_copy(local,data,sub_00272010);
        kernel::W32(kStack+4,0x100);
        kernel::W32(0x12010,local);
        kernel::W32(app + 4, 2);
        kernel::W32(0x53F2D4, 2);
        ui.store(static_cast<uint8_t>(game::UiContext::MainMenu));
        render.esp = kStack;
        assert(cars::Draw(render,memory));
        const auto first = parts[1].matrix;
        float back = 29.5f;
        std::memcpy(memory + kModel + 0x98 + 44, &back, 4);
        assert(cars::Draw(render,memory) && parts[1].matrix[4] != first[4]);
    }
    for (auto flag : {&cruise, &race, &replay}) {
        *flag = true; assert(!cars::Draw(render,memory)); *flag = false;
    }
    kernel::W32(0x53F2D4, 2);
    native_copy(local, owned, sub_00272010);
    kernel::W32(kStack + 4, 0x100);
    assert(!cars::IsRegisteredCar(local));
    assert(cars::Draw(render, memory));
    render.esp = kStack;
    const auto before_hook_draw = triangles;
    vehicle::DrawCarModel(render, memory);
    assert(render.esp == kStack + 8);
    if (!external.empty()) assert(triangles > before_hook_draw);
    render.esp = kStack;
    if (added >= 2) {
        const float first_wheel_x = parts[1].matrix[9];
        memory[count + 1] = 2;
        assert(cars::Draw(render, memory));
        assert(parts[1].matrix[9] > first_wheel_x);
        memory[count + 1] = 1;
    }
    kernel::W32(0x12014, 0x13100);
    assert(!cars::Draw(render, memory));
    kernel::W32(0x12014, 0x13000);
    kernel::W32(local + 4, 0);
    assert(cars::Draw(render, memory));
    kernel::W32(local + 4, 1);
    memory[count + 1] = 0;
    assert(!cars::Draw(render, memory));
    memory[count + 1] = 1;
    kernel::W32(0x53F2D4, 1);
    assert(!cars::Draw(render, memory));
    kernel::W32(0x53F2D4, 2);
    constexpr uint32_t staged = 0x6B000, settings = 0x6D000;
    kernel::W32(0x53F2E4, settings);
    kernel::W32(settings + 0x120, staged);
    memory[count + 1] = 0;
    kernel::W32(0x12010, 0);
    native_copy(staged, custom, sub_00272010);
    kernel::W32(kStack + 4, 0x100);
    assert(cars::Draw(render, memory));
    native_copy(local, custom, sub_00272010);
    kernel::W32(0x12010, local);
    kernel::W32(kStack + 4, 0x100);
    assert(cars::Draw(render, memory));
    if (external.empty()) {
        const uint32_t no_wheel = custom + 2 * stride;
        native_copy(local, no_wheel, sub_00272010);
        kernel::W32(0x12010, local);
        memory[count + 1] = 3;
        ground_probe_enabled = true;
        ground_probe_y = 19.7f;
        ground_probe_calls = 0;
        kernel::W32(kStack + 4, 0x100);
        render.esp = kStack;
        assert(cars::Draw(render, memory));
        assert(ground_probe_calls == 1 && parts.size() == 1);
        assert(std::abs(parts[0].matrix[10] - 20.2f) < 0.0001f);
        ground_probe_enabled = false;
        native_copy(local, custom + 3 * stride, sub_00272010);
        kernel::W32(kStack + 4, 0x100);
        capture_car = true;
        auto draw_options = [&] {
            car_batches.clear();
            assert(cars::Draw(render, memory));
            assert(car_batches.size() == 5);
        };
        draw_options();
        assert(car_batches[0].base_op == 1 && car_batches[3].x == 0 && car_batches[4].x == 0);
        cars::AppearanceState style;
        style.has_primary = style.has_secondary = style.has_tertiary = true;
        style.primary = {.25f, .5f, .75f};
        style.secondary = {1, 0, 0};
        style.tertiary = {0, 0, 1};
        style.selections = {{"livery", "race"}, {"vinyls", "stripe"}, {"spoiler", "sport"}, {"wheels", "alloy"}};
        assert(cars::SetAppearance("racer", "d", style));
        game::Telemetry().steer_axis.store(1);
        const float travel = 30.f;
        std::memcpy(memory + kModel + 0x98 + 44, &travel, 4);
        draw_options();
        assert(car_batches[0].base_op == 4 && car_batches[0].overlay_op == 14);
        assert(car_batches[0].diffuse == style.primary && car_batches[1].diffuse == style.secondary);
        assert(car_batches[1].base_op == 4 && car_batches[2].diffuse[1] == 1);
        assert(car_batches[3].x == 2 && car_batches[4].x == 1 && car_batches[4].world_x == 11);
        assert(car_batches[4].roll != 1 && car_batches[4].steer != 1);
        game::Telemetry().steer_axis.store(0);
        style.selections = {{"vinyls", "stripe"}};
        assert(cars::SetAppearance("racer", "d", style));
        draw_options();
        assert(car_batches[0].base_op == 14 && car_batches[0].overlay_op == 1);
        assert(car_batches[1].base_op == 4 && car_batches[1].overlay_op == 1);
        assert(car_batches[2].diffuse == style.tertiary && car_batches[3].x == 0 && car_batches[4].x == 0);
        assert(cars::ResetAppearance("racer", "d"));
        cars::VehicleComponent lamp;
        lamp.id = "headlamp"; lamp.obj = "lamp.obj"; lamp.state = "headlights";
        lamp.x = .75f; lamp.yaw = .3f; lamp.scale = .5f; lamp.emission = 1.5f;
        lamp.has_color = true; lamp.color = {1, .1f, .05f};
        std::string component_error;
        assert(!cars::SetComponent("other-mod", "d", lamp, component_error));
        assert(cars::SetComponent("racer", "d", lamp, component_error));
        world::ClearAll(true);
        auto draw_components = [&](size_t count) {
            car_batches.clear(); assert(cars::Draw(render, memory)); assert(car_batches.size() == count);
        };
        memory[0x13232] = 0;
        draw_components(5);
        memory[0x13232] = 1;
        draw_components(6);
        assert(car_batches.back().diffuse == lamp.color && std::abs(car_batches.back().world_x - 10.75f) < .001f);
        lamp.pitch = .4f; lamp.roll = -.2f;
        assert(cars::SetComponent("racer", "d", lamp, component_error));
        draw_components(6);
        const auto& lamp_matrix = car_batches.back().world;
        assert(std::abs(lamp_matrix[9] + .5f*std::sin(.4f)) < .001f);
        assert(std::abs(lamp_matrix[1] + .5f*std::cos(.4f)*std::sin(-.2f)) < .001f);
        auto broken = lamp; broken.obj = "missing.obj";
        assert(!cars::SetComponent("racer", "d", broken, component_error));
        draw_components(6);
        lamp.state = "manual";
        assert(cars::SetComponent("racer", "d", lamp, component_error));
        draw_components(5);
        assert(cars::SetDetail("racer", "d", "headlamp", true));
        assert(cars::SetDetailPosition("racer", "d", "headlamp", -1, 0, 0));
        draw_components(6);
        assert(std::abs(car_batches.back().world_x - 9) < .001f);
        assert(!cars::RemoveComponent("other-mod", "d", "headlamp"));
        assert(cars::RemoveComponent("racer", "d", "headlamp"));
        draw_components(5);
        // An OBJ component can also replace a declared native-mesh detail.
        native_copy(local, custom, sub_00272010);
        kernel::W32(kStack + 4, 0x100);
        assert(cars::SetComponent("racer", "a", lamp, component_error));
        assert(cars::SetDetail("racer", "a", "headlamp", true));
        car_batches.clear();
        assert(cars::Draw(render, memory) && car_batches.size() == 1);
        for (const auto& part : parts) assert(part.emission != 1.5f);
        assert(cars::RemoveComponent("racer", "a", "headlamp"));
        native_copy(local, custom + 3 * stride, sub_00272010);
        kernel::W32(kStack + 4, 0x100);
        for (int i = 0; i < 16; ++i) {
            lamp.id = "lamp" + std::to_string(i);
            assert(cars::SetComponent("racer", "d", lamp, component_error));
        }
        lamp.id = "overflow";
        assert(!cars::SetComponent("racer", "d", lamp, component_error));
        for (int i = 0; i < 16; ++i) assert(cars::RemoveComponent("racer", "d", "lamp" + std::to_string(i)));
        memory[0x13232] = 0;
        capture_car = false;
        std::puts("Per-car components: native/OBJ bodies, lamp state, material, transform, replacement, unload retention and limits passed");
        std::puts("Appearance geometry, texture layers, paint, persistence and registered NOS checks passed");
        memory[count + 1] = 1;
        native_copy(local, custom, sub_00272010);
        kernel::W32(0x12010, local);
        memory[count + 1] = 0;
    }
    native_copy(staged, owned, sub_00272010);
    kernel::W32(0x12010, 0);
    kernel::W32(kStack + 4, 0x100);
    assert(!cars::Draw(render, memory));
    memory[count + 1] = 1;
    kernel::W32(0x12010,owned);
    kernel::W32(kStack + 4, 0x100);
    assert(cars::Draw(render,memory));
    if (external.empty()) {
        constexpr uint32_t kNosFx = 0x70000, kModelData = 0x72000, kUpgrades = 0x78000, kSkeleton = 0x7B000, kOrigPalette = 0x7C000;
        kernel::W32(kNosFx, kModel);
        kernel::W32(kModel + 0x18u, kModelData);
        kernel::W32(kModel + 0x2F0u, kUpgrades);
        kernel::W32(kModel + 0xD0u, kSkeleton);
        kernel::W32(kSkeleton + 0x0Cu, kOrigPalette);
        kernel::W32(kModelData + 0x170Cu, 77u);
        kernel::W32(kModelData + 0x3190u, 88u);
        kernel::W32(kModelData + 0x296Cu, 99u);
        kernel::W32(kModelData + 0x2970u, 100u);
        kernel::W32(kUpgrades + 0x11E4u, 3u);
        memory[kUpgrades + 0x11E8u] = 0u;
        kernel::W32(app + 4u, 2u);
        kernel::W32(0x12014u, 0x13000u);
        kernel::W32(kModel - 4u, 0x13000u);
        native_copy(local, custom, sub_00272010);
        kernel::W32(0x12010u, local);
        memory[count + 1] = 0;

        auto call_flames = [&](uint32_t esp = kStack) {
            flame_called = false;
            flame_captured_count = 0xEEEEEEEEu;
            flame_capture.clear();
            X86Context fc{};
            fc.ecx = kNosFx;
            fc.esp = esp;
            sub_00113F20(fc, memory);
            assert(flame_called && fc.esp == esp + 8u);
            assert(kernel::R32(kModelData + 0x170Cu) == 77u);
            assert(kernel::R32(kModelData + 0x3190u) == 88u);
            assert(kernel::R32(kModelData + 0x296Cu) == 99u);
            assert(kernel::R32(kModelData + 0x2970u) == 100u);
            assert(kernel::R32(kUpgrades + 0x11E4u) == 3u);
            assert(memory[kUpgrades + 0x11E8u] == 0u);
            assert(kernel::R32(kSkeleton + 0x0Cu) == kOrigPalette);
        };

        // Default: falls back to native donor emitter.
        call_flames();
        assert(flame_captured_count == 0xFFFFFFFFu);

        std::memcpy(memory + kModel + 0x98u, frame.data(), sizeof(frame));
        // Two custom emitters with identity pose (10, 20, 30) and zero ground raise.
        assert(cars::SetNitroFlamePositions("racer", "a", {
            {-0.5f, 0.25f, 1.5f, 0.0f, 0.0f, 1.0f},
            {0.5f, 0.35f, 1.6f, 0.0f, 0.2f, 1.0f},
        }));
        call_flames();
        assert(flame_captured_count == 2u && flame_capture.size() == 2u);
        assert(std::abs(flame_capture[0][9] - 9.5f) < 1e-4f);
        assert(std::abs(flame_capture[0][10] - 20.25f) < 1e-4f);
        assert(std::abs(flame_capture[0][11] - 31.5f) < 1e-4f);
        assert(std::abs(flame_capture[0][8] - 1.0f) < 1e-4f);
        assert(std::abs(flame_capture[1][9] - 10.5f) < 1e-4f);
        assert(flame_capture[1][7] > 0.1f && flame_capture[1][8] > 0.9f);

        // Empty list disables emitters cleanly.
        assert(cars::SetNitroFlamePositions("racer", "a", {}));
        call_flames();
        assert(flame_captured_count == 0u && flame_capture.empty());

        // Online/replay/other-car guards leave donor emitter untouched.
        assert(cars::SetNitroFlamePosition("racer", "a", 0.0f, 0.3f, 1.2f));
        cruise = true; call_flames(); cruise = false;
        assert(flame_captured_count == 0xFFFFFFFFu);
        kernel::W32(kModel - 4u, 0x13100u); call_flames(); kernel::W32(kModel - 4u, 0x13000u);
        assert(flame_captured_count == 0xFFFFFFFFu);

        // Reset restores donor emitter.
        assert(cars::ResetNitroFlames("racer", "a"));
        call_flames();
        assert(flame_captured_count == 0xFFFFFFFFu);
        memory[count + 1] = 1;
    }
    std::ofstream(dir/".disabled") << "1";
    Reload(); sync();
    assert(!cars::HasVehicles() && memory[count] == 1 && !memory[count+1]);
    assert(!std::strcmp(reinterpret_cast<char*>(memory+owned+0xF9),"My car"));
    fs::remove_all(dir);
    lua::Shutdown();
}

static void setup_cruise() {
    std::memset(memory, 0, sizeof(memory));
    race = cruise = replay = wall = false;
    ground_probe_enabled = true;
    ground_probe_y = 1;
    game::Telemetry().ui_context = static_cast<uint8_t>(game::UiContext::Gameplay);
    kernel::W32(0x53f2d4, 2);
    kernel::W32(0x533e24, 0x10000);
    kernel::W32(0x10004, 0x10500);
    kernel::W32(0x10510, 1);
    kernel::W32(0x558814, 0x11000);
    kernel::W32(0x11008, 0x12000);
    kernel::W32(0x12014, 0x13000);
    kernel::W32(0x12054, 0x27000);
    kernel::W32(0x2700c, 0x28000);
    kernel::W32(0x2710c, 0x28100);
    kernel::W32(0x2802c, 0x29000);
    kernel::W32(0x2812c, 0x29000);
    kernel::W32(0x1301c, 0x14000);
    kernel::W32(kModel - 4, 0x13000);
    kernel::W32(0x13008, 0x15000);
    kernel::W32(0x15004, 0x13000);
    kernel::W32(0x15068, 0x16000);
    kernel::W32(0x16004, 0x14000);
    kernel::W32(0x16010, 0x17000);
    auto frame = Scale3{}.World(0, 10, 1.4f, 10);
    std::memcpy(memory + 0x2900c, frame.data(), sizeof(frame));
    std::memcpy(memory + 0x14010, frame.data(), sizeof(frame));
    kernel::W32(0x50152c, 0x2C000);
    kernel::W32(0x2C008, 0x2D000);
    kernel::W16(0x2D12C, 1);
    kernel::W32(0x2D130, 0x30000);
    kernel::W32(0x5580f0, 0x22000);
    kernel::W32(0x22020, 0x23000);
    kernel::W32(0x300fc, 0x24000);
    kernel::W32(0x30138, 0x25000);
    frame[11] = 7;
    std::memcpy(memory + 0x30034, frame.data(), sizeof(frame));
    const float dt = .05f;
    std::memcpy(memory + 0x4b2d48, &dt, 4);
}

static void check_parked_body() {
    setup_cruise();
    constexpr uint32_t sleep = 0x3c000, bound = 0x3d000;
    kernel::W32(0x16064, sleep);
    kernel::W32(0x1600c, bound);
    memory[bound + 7] = 1;
    const float offset = .5f;
    std::memcpy(memory + bound + 0x30, &offset, 4);
    kernel::W32(sleep + 4, 2);
    for (uint32_t off = 0x48; off <= 0x60; off += 4) kernel::W32(0x16000 + off, 0x3f800000);
    const auto frame = Scale3{}.World(.4f, 15, 2, 17);
    game::cheats::SyncColliderNoSweepAfterPlace(0x15000, 0x14000, frame.data(), nullptr);
    assert(kernel::R32(0x16064) == sleep && kernel::R32(sleep + 4) == 2);
    assert(std::memcmp(memory + 0x14010, frame.data(), sizeof(frame)) == 0);
    assert(std::abs(game::safe_mem::ReadF32(0x17084) - 2.5f) < .001f);
    for (uint32_t off = 0x48; off <= 0x60; off += 4) assert(!kernel::R32(0x16000 + off));
    // Repeated on-foot ticks and entering an NPC must retain the same object.
    for (int i = 0; i < 20; ++i) {
        game::cheats::SyncColliderNoSweepAfterPlace(0x15000, 0x14000, frame.data(), nullptr);
        assert(kernel::R32(0x16064) == sleep);
    }
    std::puts("Production parking preserves phSleep, center of gravity and sweep reset");
}

static void check_train_audio() {
    constexpr uint32_t segment = 0x41000, loop = 0x41100, horn = 0x41200, body = 0x41300;
    auto put = [](uint32_t a, float n) { std::memcpy(memory+a, &n, sizeof(n)); };
    kernel::W32(0x53f2e0, 0x41400);
    kernel::W32(0x41400, 3);
    kernel::W32(segment+0x24, body);
    kernel::W32(segment+0x2c, loop);
    kernel::W32(segment+0x30, horn);
    for (auto sound : {loop, horn}) {
        kernel::W32(sound, 0x46e168);
        put(sound+0x58, 110);
        memory[sound+0x6c] = 1;
    }
    put(body+0x20, 1);
    put(body+0x34, 30);
    game::train_audio::Passes passes;
    int horns = 0, loops = 0, stops = 0, updates = 0;
    auto tick = [&] {
        passes.Segment(segment, [&] {
            ++updates;
            for (auto slot : {segment+0x2c, segment+0x30}) {
                const auto sound = kernel::R32(slot);
                if (!sound || !memory[sound+0x6c]) continue;
                ++(sound == horn ? horns : loops);
                kernel::W32(sound+0x0c, 1);
                memory[sound+0x6c] = 0;
            }
        }, [&](uint32_t sound) {
            ++stops;
            kernel::W32(sound+0x0c, 0);
            memory[sound+0x6c] = 1;
        });
        assert(kernel::R32(segment+0x2c) == loop && kernel::R32(segment+0x30) == horn);
    };
    kernel::W32(0x5364cc, 0);
    tick();
    kernel::W32(0x5364cc, 1);
    put(0x536508, 140);
    tick();
    assert(!loops && !horns);
    kernel::W32(0x5364cc, 2);
    put(0x536584, 40);
    tick();
    kernel::W32(horn+0x0c, 0);
    memory[horn+0x6c] = 1;
    tick();
    assert(loops == 1 && horns == 1);
    put(body+0x34, 300);
    tick();
    tick();
    assert(stops == 1 && loops == 1);
    put(body+0x34, 90);
    tick();
    assert(loops == 2 && horns == 2);
    put(body+0x20, 0);
    tick();
    assert(stops == 3);
    kernel::W32(0x41400, 2);
    tick();
    assert(updates == 9 && horns == 3 && loops == 3);
    kernel::W32(0x41400, 3);
    put(body+0x20, 1);
    tick();
    memory[horn+0x6c] = 1;
    kernel::W32(horn+0x0c, 0);
    tick();
    assert(horns == 3);
    passes.horns.clear();
    tick();
    assert(horns == 4);
    kernel::W32(0x5364cc, 0);
    tick();
    assert(stops == 5);
    std::puts("Tokyo train distance, horn rearm and listener checks passed");
}

static void check_drive_profiles(const fs::path& model) {
    setup_cruise();
    auto put = [](uint32_t address, float f) { std::memcpy(memory+address,&f,sizeof(f)); };
    auto get = [](uint32_t address) { return game::safe_mem::ReadF32(address); };
    memory[0x53f80c] = 1;
    kernel::W32(0x557eb0,0x37000);
    kernel::W16(0x557eb4,1);
    kernel::W32(0x37008,6);
    kernel::W32(0x15018,2);
    kernel::W32(0x1501c,0x35000);
    kernel::W32(0x35000,0x35100);
    kernel::W32(0x35004,0x35400);
    memory[0x35265] = memory[0x35565] = 1;
    put(0x17004,250);
    put(0x30058,11);
    put(0x300e0,12);
    const auto dir = root/"mods/drive";
    fs::create_directories(dir);
    fs::copy_file(model,dir/"rider.m3a");
    std::ofstream(dir/"main.lua") << R"lua(
        local p = mc3.player
        local rider = assert(mc3.actor.load('rider.m3a'))
        local id, stage = nil, 0
        local sedan = {vehicle_class=1,top=108,accel=4,brake=9,drag=.001,grip=.85,loss=.75,
                       wheelbase=3.2,steering=30,half_width=1.2,half_length=2.7,traffic_speed=36}
        assert(not p.vehicle_profile(0,sedan))
        mc3.on('tick',function()
            local s = p.cruise()
            if not s then return end
            local t = assert(p.traffic()[1])
            assert(s.personal_class==6 and not p.vehicle_profile(0))
            if s.started then
                assert(s.bike and not s.profiled and not t.profiled and not p.vehicle_profile('active',sedan))
                id = t.id
                assert(p.vehicle_profile(id,sedan) and p.vehicle_profile(id).top==108)
                assert(not p.vehicle_profile(id+1,sedan) and not p.vehicle_profile(0,sedan))
                local bad=p.vehicle_profile(id)
                bad.grip=0/0
                assert(not p.vehicle_profile(id,bad) and not p.vehicle_bounds(id,.6,1,true))
                assert(p.vehicle_profile(id).grip>.8)
                stage = 1
            elseif stage==1 then
                assert(t.id==id and t.profiled and t.native_class==0 and t.vehicle_class==1 and not t.bike)
                if s.camera then
                    assert(p.enter(false)=='traffic')
                    assert(p.vehicle_profile('active').top==108)
                    stage = 2
                else assert(p.move(10,0,0)) end
            elseif stage==2 then
                assert(s.traffic and s.traffic_id==id and s.profiled and s.vehicle_class==1 and not s.bike)
                assert(not mc3.car.is_bike() and not p.handling(100,1,1,0,1,1))
                assert(not s.wheelie and not s.stoppie and not s.engine_rev)
                if s.flash then
                    assert(s.speed<=108.01 and s.forward_speed>0)
                    local edit=p.vehicle_profile('active')
                    edit.top=72
                    assert(p.vehicle_profile('active',edit) and p.vehicle_profile(id).top==72)
                elseif s.camera then
                    assert(p.exit())
                    assert(not p.vehicle_profile('active') and p.vehicle_profile(id).vehicle_class==1)
                    stage=3
                end
            elseif stage==3 then
                assert(s.on_foot and s.bike and s.vehicle_class==6 and t.parked)
                assert(p.vehicle_profile(id,nil) and not p.vehicle_profile(id))
                assert(p.enter(true)=='personal')
                stage=4
            elseif stage==4 then
                assert(not s.traffic and s.bike and not s.profiled and s.vehicle_class==6)
                assert(s.wheelie==s.gas and s.stoppie==s.brake)
                assert(not mc3.actor.draw(rider,0,0,0,0,0,1,{roll=0/0}))
                if s.camera then
                    local ok,a=p.exit({bail=true})
                    assert(ok and a.carry and a.vehicle_y>3 and a.y==1)
                    assert(p.move(0,0,0,3.5,0,{carry=true}).distance==0)
                    stage=5
                else
                    assert(p.personal_rider() and mc3.actor.draw(rider,0,0,1,0,0,1,{attach=0,roll=.2}))
                    assert(mc3.actor.draw(rider,0,0,1,0,0,1,{attach=0,pitch_follow=0,roll_follow=0}))
                    assert(mc3.actor.draw(rider,0,0,1,0,0,1,{attach=0,pitch_follow=.5,roll_follow=.5}))
                    assert(not mc3.actor.draw(rider,0,0,1,0,0,1,{attach=0,pitch_follow=-.1}))
                    assert(not mc3.actor.draw(rider,0,0,1,0,0,1,{attach=0,roll_follow=0/0}))
                    assert(not mc3.actor.draw(rider,0,0,1,0,0,1,{pitch_follow=.5}))
                end
            elseif stage==5 then
                local pos=assert(p.move(0,0,0,3.5,0,{carry=true}))
                assert(pos.distance>3.5 and pos.distance<4.01)
                stage=6
            else
                assert(p.move(0,0,0,3.5,0,{carry=true}).distance==0)
                assert(p.vehicle_profile(0,{vehicle_class=2,top=180,accel=6,brake=10,drag=0,grip=1,loss=.8}))
                assert(p.cruise().personal_class==2 and p.vehicle_profile(0,nil) and p.cruise().personal_class==6)
            end
        end)
    )lua";
    std::vector<ModInfo> mods(1);
    mods[0].folder = "drive";
    mods[0].path = dir.string();
    mods[0].has_script = true;
    lua::LoadAll(mods);
    assert(mods[0].script_loaded);
    X86Context ctx{};
    ctx.esp = kStack;
    auto tick = [&](player::Input input={}) {
        player::Capture(input);
        OnFrameTick(ctx,memory);
        const auto log = read_file(dir.parent_path()/"drive.log");
        if (log.find("[ERROR]") != std::string::npos) std::fprintf(stderr,"%s\n",log.c_str());
        assert(log.find("[ERROR]")==std::string::npos);
    };
    tick();
    assert(std::abs(get(0x300e0)-11.55f)<.001f);
    put(0x300e0,0);
    for (int i=0;i<6;++i) tick();
    tick({.camera=true});
    Matrix34 saved;
    assert(player::ParkedFrame(0x13000,saved.data()) && saved[9]==10 && saved[11]==10);
    assert(!player::DrivingBike(true) && player::DrivingProfiledCar());
    // PlaceOnRoad resets the body basis. Introduce banking after takeover
    // to exercise stabilization against a live driving pose.
    put(0x17060,.2f);
    put(0x17048,1.5f);
    tick({.steer=.5f,.gas=true,.throttle=.5f});
    assert(std::abs(get(0x1704c)+.089f)<.0001f && get(0x17048)==1.5f);
    assert(std::abs(get(0x17034)+22.25f)<.001f);
    float delta[3]{0,0,0};
    assert(!player::AdjustDriveRotation(0x27100,.05f,delta));
    assert(player::AdjustDriveRotation(0x17000,.05f,delta) && delta[1]<0 && delta[2]<0);
    put(0x1704c,-60);
    tick({.gas=true});
    assert(get(0x1704c)==-30 && get(0x300e0)==30);
    tick({.gas=true,.flash=true});
    assert(get(0x1704c)==-20 && get(0x150b0)==20);
    tick({.brake=true});
    assert(get(0x1704c)>-19.6f && get(0x1704c)<-19.4f);
    put(0x1704c,0);
    tick();
    assert(get(0x1704c)==0);
    tick({.camera=true});
    assert(player::OnFoot() && !player::DrivingProfiledCar() && player::DrivingBike(true));
    tick();
    assert(!player::OnFoot() && !player::HasHiddenVehicle() && get(0x1403c)==10);
    memory[0x35265] = 0;
    auto pitch = [&](float angle) {
        put(0x14020,std::cos(angle)); put(0x14024,std::sin(angle));
        put(0x1402c,-std::sin(angle)); put(0x14030,std::cos(angle));
    };
    pitch(.3f);
    tick({.gas=true});
    const auto pose = Scale3{}.World(0,14,1.4f,13);
    std::memcpy(memory+kModel+0x98,pose.data(),sizeof(pose));
    kernel::W32(kStack+4,0x100);
    ctx.ecx=kModel;
    vehicle::DrawCarModel(ctx,memory);
    ctx.esp=kStack;
    media::Render();
    assert(saw_live_rider);
    capture_actor_matrices = true;
    const float cp = std::cos(.6f), sp = std::sin(.6f), cr = std::cos(.4f), sr = std::sin(.4f);
    const Matrix34 tilted{cr,-sr*cp,-sr*sp, sr,cr*cp,cr*sp, 0,-sp,cp, 14,1.4f,13};
    media::RiderRenderPose(0x13000, tilted.data());
    actor_matrices.clear();
    media::Render();
    assert(actor_matrices.size() == 3);
    assert(std::abs(actor_matrices[1][1]) < .001f && std::abs(actor_matrices[1][5]-1) < .001f);
    assert(std::abs(actor_matrices[2][9]+std::sin(.3f)) < .001f);
    assert(std::abs(actor_matrices[2][1]+std::sin(.2f)*std::cos(.3f)) < .001f);
    for (int i = 12; i < 15; ++i) assert(std::abs(actor_matrices[0][i]-actor_matrices[1][i]) < .001f);
    media::RiderRenderPose(0x13000, pose.data());
    actor_matrices.clear(); media::Render();
    assert(actor_matrices.size() == 3 && std::abs(actor_matrices[2][9]) < .001f);
    capture_actor_matrices = false;
    memory[0x35265] = 1;
    memory[0x35565] = 0;
    pitch(-.3f);
    tick({.brake=true});
    pitch(0);
    memory[0x35265] = 0;
    put(0x14038,5);
    put(0x1704c,-40);
    tick({.camera=true});
    assert(player::OnFoot() && std::abs(get(0x14038)-1.4f)<.001f);
    put(0x4b2d4c,.1f);
    tick();
    wall=true;
    tick();
    wall=false;
    tick();
    lua::Shutdown();
    fs::remove_all(dir);
    std::puts("Superbike to sedan, speed, steering, parked bike, rider and bailout checks passed");
}

static void check_traffic() {
    check_train_audio();
    setup_cruise();
    const auto dir = root / "mods/traffic";
    fs::create_directories(dir);
    {
        std::ofstream model(dir / "car.m3a", std::ios::binary);
        const uint32_t header[] = {0x3241334d, 3, 3, 1, 1};
        const uint16_t indices[] = {0,1,2};
        const float uv[6]{};
        const uint32_t colors[] = {0xff123456, 0xffffffff, 0x80000000};
        const int16_t xyz[] = {0,0,0, 4096,0,0, 0,4096,0};
        const uint32_t pixel = 0xffffffff;
        model.write((const char*)header, sizeof(header));
        model.write((const char*)indices, sizeof(indices));
        model.write((const char*)uv, sizeof(uv));
        model.write((const char*)colors, sizeof(colors));
        model.write((const char*)xyz, sizeof(xyz));
        model.write((const char*)&pixel, sizeof(pixel));
        std::ofstream(dir / "loop.pcm", std::ios::binary).write("\x00\x40\x00\xc0", 4);
    }
    std::ofstream(dir / "main.lua") << R"lua(
        local p = mc3.player
        local model = assert(mc3.actor.load("car.m3a"))
        local sound = assert(mc3.sfx.load("loop.pcm"))
        local car_id, ped_id, approach, crash_id, victim
        assert(not p.traffic() and not p.pedestrians() and not p.engine_sound(0,sound))
        assert(not p.set_population(0,0))
        mc3.on("tick", function()
            assert(not p.set_population(0,0))
            local s = p.cruise()
            if not s then return end
            local hit = s.vehicle_hit
            local car = assert(p.traffic(60,1)[1])
            assert(car.id > 0 and car.hit_player == (hit ~= nil))
            assert(not hit or hit.id == car.id)
            assert(not p.traffic(151) and not p.pedestrians(10,257) and not p.traffic(10,129))
            assert(not p.engine_sound(123456,sound))
            if s.on_foot then assert(not p.engine_sound(0,sound)) end
            if s.look_back and s.handbrake and s.gas and s.brake then
                assert(math.abs(s.animation_dt-2*s.dt)<.00001)
                local ok,v=p.replace_actor(car.id,model,0,nil,0,true,.045)
                assert(ok and v and math.abs(v.y-1)<.001)
                if s.flash then
                    assert(v.z==car.z and car.jitter==nil)
                else
                    assert(car.grounded and math.abs(v.z-car.z)>.001 and math.abs(v.z-car.z)<.21)
                    assert(math.abs(v.yaw)<.09 and (car.visual_wheel>.9 or car.visual_wheel<.1))
                end
                return
            end
            if s.look_back and s.handbrake and s.gas then
                local ped=assert(p.pedestrians()[1])
                assert(ped.native_state==5 and not ped.held and not ped.scripted)
                local path=assert(p.pedestrian_path(ped.id))
                assert(path.x==10 and path.z==20 and path.distance>2)
                assert(not p.pedestrian_path(car.id) and not p.remove_pedestrian(ped.id))
                assert(not p.pedestrian_move(ped.id,99,0) and not p.pedestrian_task(ped.id,'walk',1,0,20))
                assert(not p.pedestrian_blocked(ped.id,1,0))
                assert(p.pedestrian_event('aim',ped.x,ped.y,ped.z,10,ped.id)==1)
                assert(p.pedestrian_state(ped.id).event.kind=='aim')
                assert(p.pedestrian_look_at(ped.id,12,20,1))
                assert(p.pedestrian_move(ped.id,1,0) and not p.pedestrian_move(ped.id,1,0))
                assert(p.pedestrian_state(ped.id).x>ped.x and p.pedestrian_task(ped.id,'wait',.2))
                assert(p.pedestrian_state(ped.id).task=='wait' and p.pedestrian_task(ped.id,'native'))
                assert(not p.spawn_pedestrian(9999,0,0,0))
                local id=assert(p.spawn_pedestrian(12,1,18,0))
                assert(p.pedestrian_state(id).scripted and not p.pedestrian_path(id))
                assert(p.pedestrian_task(id,'flee',.75,2,0) and p.remove_pedestrian(id))
                assert(not p.pedestrian_state(id))
                local pos=assert(p.move(0,0,0,0))
                local q=assert(p.world_to_screen(pos.x,pos.y+1.4,pos.z-20))
                assert(math.abs(q.x-.5)<.001 and math.abs(q.y-.5)<.001 and math.abs(q.depth-20)<.001)
                assert(not p.world_to_screen(pos.x,pos.y,pos.z+1))
                assert(not p.world_to_screen(pos.x+11,pos.y,pos.z-10))
                local side=assert(p.world_to_screen(pos.x+5,pos.y+6.4,pos.z-10))
                assert(math.abs(side.x-.75)<.001 and math.abs(side.y-.25)<.001)
                assert(not p.personal_rider())
                assert(not p.replace_actor(car.id,model,0,nil,0,true,.3))
                local ok,v=p.replace_actor(car.id,model,0,nil,0,true,.05,0,.5)
                assert(ok and v and v.z==car.z and v.y==1)
                return
            end
            if s.look_back and s.handbrake then
                local list = assert(p.pedestrians(150,256))
                assert(#list == 1)
                local ped = list[1]
                if not victim then
                    assert(not ped.held and not ped.vehicle_hit and not car.crashing)
                    crash_id, victim = car.id, ped.id
                    assert(not p.vehicle_bounds(ped.id,.55,1.4,true))
                    assert(not p.vehicle_bounds(0,.1,1.4,true))
                    assert(not p.hold_pedestrian(car.id,1) and not p.hold_pedestrian(ped.id,31))
                    assert(not p.replace_actor(ped.id,model,0,nil,0,false,.26))
                    assert(p.replace_actor(ped.id,model,0,nil,0,false,.055))
                elseif car.crashing then
                    assert(car.id == crash_id and ped.id == victim)
                    assert(ped.vehicle_hit.id == crash_id and math.abs(ped.vehicle_hit.vz+12)<.001)
                    assert(not p.hold_traffic(car.id,1) and p.hold_pedestrian(victim,.20))
                elseif s.flash then
                    assert(car.id == crash_id and ped.id == victim and ped.held and not ped.vehicle_hit)
                    assert(p.hold_pedestrian(victim,0))
                elseif s.brake then
                    assert(ped.id == victim and not ped.held and p.hold_pedestrian(victim,1))
                else
                    assert(ped.id ~= victim and not ped.held and not p.hold_pedestrian(victim,0))
                end
                return
            end
            if s.look_back and s.camera then
                assert(p.vehicle_bounds(car.id,.55,1.4,true))
                assert(p.vehicle_bounds(0,.55,1.4,true))
                assert(p.replace_actor(0,model) and not p.replace_actor(0,model))
                assert(mc3.actor.draw(model,0,0,0,0,0,1,{attach=0}))
                if not s.on_foot then
                    local ok, landing = p.exit()
                    assert(ok and math.abs(landing.side+.9)<.001 and landing.forward==0 and landing.yaw==0)
                    return
                end
                local preview = p.entry_preview()
                if s.gas then
                    assert(not preview and not p.entry_target())
                else
                    assert(preview.bike and preview.id == car.id and not preview.token)
                    local door = p.entry_target()
                    assert(door.id == car.id and door.vehicle_x == preview.vehicle_x and door.bike)
                    assert(door.distance > 4 and not door.ready and not p.enter(door.token))
                end
                return
            end
            if s.gas and s.camera then
                assert(p.move(0,0,0,3.5,-10))
                return
            end
            if s.look_back then
                local cars, peds = p.traffic(80,13), p.pedestrians(60,12)
                assert(#cars == 13 and #peds == 12)
                for i = 1, 12 do
                    assert(cars[i].distance < cars[i+1].distance)
                    assert(p.replace_actor(cars[i].id,model,0,nil,0,true))
                    assert(p.replace_actor(peds[i].id,model))
                    assert(p.engine_sound(cars[i].id,sound,.125) == (i <= 8))
                end
                assert(p.replace_actor(cars[13].id,model))
                assert(p.replace_actor(0,model))
                for i = 1,130 do
                    assert(mc3.actor.draw(model,0,0,0,0,0,1,{attach=cars[(i-1)%13+1].id}))
                end
                assert(not mc3.actor.draw(model,0,0,0,0,0,1,{attach=0}))
                assert(mc3.actor.draw(model,0,0,0,0))
                assert(p.engine_sound(0,sound))
                return
            end
            if s.handbrake then
                local ped = assert(p.pedestrians()[1])
                assert(car.id ~= ped.id and not p.replace_actor(car.id,model,-1))
                assert(not mc3.actor.draw(model,0,0,0,0,0,1,{attach=car.id}))
                assert(p.replace_actor(car.id,model,0,nil,0,true) and not p.replace_actor(car.id,model))
                assert(not mc3.actor.draw(model,0,0,0,0,0,1,{screen=true,attach=car.id}))
                assert(not mc3.actor.draw(model,0,.25,.25,0,0,.5,{screen=true,tint=0x1000000}))
                assert(mc3.actor.draw(model,0,.25,.25,0,0,.5,{screen=true,tint=0x00ff00}))
                assert(mc3.actor.draw(model,0,2,0,4,0,1,{attach=car.id}))
                assert(p.replace_actor(ped.id,model,0,ped.yaw))
                assert(not p.engine_sound(ped.id,sound))
                assert(not p.engine_sound(car.id,sound,1,1,0,true))
                assert(not p.engine_sound(car.id,sound,2))
                assert(p.engine_sound(car.id,sound,1,.5,1))
                if car_id then
                    local door = assert(p.entry_target(approach.token,1.65,-.4))
                    assert(door.vehicle_yaw == 0 and math.abs(door.x-8.35)<.001 and math.abs(door.z-10.4)<.001)
                    assert(s.zoom == 4)
                    assert(car.id == car_id and ped.id == ped_id and car.held)
                    assert(car.stopped and car.ai_stopped and math.abs(ped.vx-2)<.001)
                    assert(p.hold_traffic(car.id,0))
                else
                    local preview = assert(p.entry_preview())
                    assert(not preview.token and not p.entry_preview())
                    approach = assert(p.entry_target())
                    assert(preview.kind == approach.kind and preview.vehicle_x == approach.vehicle_x)
                    assert(approach.kind == "personal" and not p.move(0,0,0,.5))
                    local pos = assert(p.move(0,0,0,0,0,{zoom=4}))
                    assert(pos.aim_origin.x == pos.x and pos.aim_origin.z == pos.z)
                    assert(not car.held and p.hold_traffic(car.id,2))
                end
                car_id, ped_id = car.id, ped.id
            elseif car_id then
                assert(car_id ~= car.id and not p.hold_traffic(car_id,1))
                assert(not p.replace_actor(ped_id,model))
                car_id, ped_id = nil, nil
            end
            if not s.on_foot and s.gas then
                assert(p.engine_sound(0,sound,.5,1,-1))
            end
            if not s.on_foot and s.brake then
                assert(p.engine_sound(0,sound,1,1,0,true))
            end
            if s.steer == 0 and s.forward == 0 then
                assert(not hit)
            else
                assert(hit and math.abs(hit.vx-128*s.steer) < .001)
                assert(math.abs(hit.vz-128*s.forward) < .001)
                assert(math.abs(hit.speed-math.sqrt(hit.vx^2+hit.vz^2)) < .001)
                assert(p.cruise().vehicle_hit.speed == hit.speed)
                assert((s.contact_speed > 0) == s.flash)
            end
            if s.gas then
                assert(not p.set_population(1.1,1) and not p.set_population(0,-1))
                assert(not p.set_population(0/0,1))
                local people,cars = p.set_population(.5,.25)
                assert(people == (not s.brake) and cars)
                assert(not p.set_population())
            elseif s.brake then
                local people,cars = p.set_population()
                assert(people and cars)
            elseif s.camera then
                assert(p.enter(true) == "personal")
            end
        end)
    )lua";
    std::vector<ModInfo> mods(1);
    mods[0].folder = "traffic";
    mods[0].path = dir.string();
    mods[0].has_script = true;
    const auto log = dir.parent_path() / "traffic.log";
    lua::LoadAll(mods);
    assert(mods[0].script_loaded);
    X86Context ctx{};
    ctx.esp = kStack;
    auto tick = [&](player::Input input = {}) {
        player::Capture(input);
        OnFrameTick(ctx, memory);
        assert(read_file(log).find("[ERROR]") == std::string::npos);
    };
    auto put = [](uint32_t addr, float value) { std::memcpy(memory + addr, &value, 4); };
    auto car = [&](float x, float z, float speed, float yaw = 0, float y = 1.4f) {
        const auto frame = Scale3{}.World(yaw, 8.35f+x, y, 10+z);
        std::memcpy(memory + 0x30034, frame.data(), sizeof(frame));
        put(0x300e0, speed);
    };
    tick();
    assert(player::OnFoot());
    kernel::W32(0x53891c, 0x31000);
    kernel::W32(0x31000, 0x31100);
    memory[0x311fc] = memory[0x311fd] = 1;
    kernel::W32(0x311a0, 0x33000);
    kernel::W16(0x311a4, 1);
    kernel::W32(0x33000, 0x34000);
    kernel::W32(0x34014, 0x46e95c);
    std::memcpy(memory + 0x340e4, memory + 0x30034, sizeof(Matrix34));
    put(0x53f5dc,.5f);
    put(0x53f5e8,.25f);
    kernel::W32(0x13010,0x35000);
    kernel::W32(0x35050,0x36000);
    tick({.handbrake=true});
    assert(media::Replaced(0x30010) && media::Replaced(0x34014));
    assert(player::ReplacingTrafficEngine(0x30000) && !player::ReplacingEngine(0x36000));
    check_occupant_order = true;
    d3d::State().transforms[3] = {1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,0,0};
    media::Render();
    assert(saw_screen && saw_attachment && !check_occupant_order && player::CameraZoom() == 4);
    float pcm[6]{};
    media::MixInto(pcm,3,2);
    assert(pcm[0]==0 && pcm[1]==.25f && pcm[3]==0 && pcm[5]==-.25f);
    kernel::W32(0x300fc, 0x24100);
    memory[0x300b2] = 1;
    put(0x34108,10.1f);
    tick({.handbrake=true});
    assert(player::CameraZoom() == 1);
    media::MixInto(pcm,1,2);
    assert(pcm[1]==.25f && !player::OwnsTraffic(0x30000));
    kernel::W16(0x3002c,1);
    memory[0x34148] = 0x10;
    tick();
    assert(!media::Replaced(0x30010) && !media::Replaced(0x34014));
    assert(!player::ReplacingTrafficEngine(0x30000));
    memory[0x300b2] = 0;
    kernel::W32(0x300fc, 0x24000);
    memory[0x34148] = 0;
    kernel::W32(0x340c8,0x25100);
    kernel::W32(0x311c4,0x33100);
    kernel::W32(0x33100,0x34000);
    kernel::W16(0x311c8,1);
    const auto victim = Scale3{}.World(0, 8.35f, 1, 23);
    std::memcpy(memory+0x340e4,victim.data(),sizeof(victim));
    kernel::W32(0x34168,5);
    kernel::W32(0x340d0,0x34600);
    kernel::W32(0x34600,0x34000);
    kernel::W32(0x34608,0x34108);
    kernel::W32(0x34610,0x34614);
    put(0x34614,10); put(0x34618,1); put(0x3461c,20);
    d3d::State().transforms[3] = {1,0,0,0, 0,1,0,0, 0,0,1,1, 0,0,0,0};
    media::Render();
    for (float hz : {30.f,60.f,120.f}) {
        put(0x4b2d48,1/hz);
        put(0x4b2d4c,2/hz);
        for (int i=0;i<20;++i) {
            const float d = i%2 ? -.1f : .1f;
            kernel::W16(0x30140,i%2 ? 1 : 127);
            car(0,hz/4+d,0,d*.8f);
            tick({.gas=true,.brake=true,.handbrake=true,.look_back=true,.flash=i==0});
        }
    }
    put(0x4b2d48,.05f); put(0x4b2d4c,0);
    car(0,16,12);
    tick({.gas=true,.handbrake=true,.look_back=true});
    std::memcpy(memory+0x340e4,victim.data(),sizeof(victim));
    car(0,15.6f,12);
    tick({.handbrake=true,.look_back=true});
    kernel::W16(0x311a4,0);
    kernel::W16(0x3002c,2);
    kernel::W32(0x3013c,0x26000);
    kernel::W32(0x300fc,0);
    car(0,15,12);
    tick({.handbrake=true,.look_back=true});
    assert(player::HeldPedestrian(0x34000));
    game::Telemetry().in_game_pause = true;
    tick();
    game::Telemetry().in_game_pause = false;
    assert(player::HeldPedestrian(0x34000));
    kernel::W16(0x3002c,1);
    kernel::W32(0x3013c,0);
    kernel::W32(0x300fc,0x24000);
    tick({.handbrake=true,.look_back=true,.flash=true});
    assert(!player::HeldPedestrian(0x34000));
    tick({.brake=true,.handbrake=true,.look_back=true});
    assert(player::HeldPedestrian(0x34000));
    kernel::W32(0x340c8,0x25200);
    assert(!player::HeldPedestrian(0x34000));
    tick({.handbrake=true,.look_back=true});
    kernel::W16(0x311c8,0);
    for (const float hz : {30.f,60.f,120.f}) {
        put(0x4b2d48, 1/hz);
        for (const float sign : {-1.f, 1.f}) {
            car(0, sign*2.4f, 12);
            tick();
            car(0, sign*(2.4f-12/hz), 12);
            tick({.forward=-sign*12/128, .flash=true});
            tick();
            car(0, sign*2.4f, 12);
            tick();
        }
        car(0, 2.4f, 0);
        tick();
    }
    put(0x4b2d48, .05f);
    car(0, 3, 120);
    tick();
    car(0, -3, 120);
    tick({.forward=-120.f/128});
    car(1.13f, -3, 120);
    tick();
    car(1.13f, 3, 120);
    tick();
    car(0, 3, 120, 0, 4);
    tick();
    car(0, -3, 120, 0, 4);
    tick();
    car(-2.5f, 0, 10, 1.5707963f);
    tick();
    car(-2, 0, 10, 1.5707963f);
    tick({.steer=10.f/128, .flash=true});
    car(-1.3f, 0, 10);
    tick();
    car(-.8f, 0, 10);
    tick({.steer=10.f/128, .flash=true});
    car(0, 3, 0);
    tick();
    car(0, 2, 0);
    tick();
    car(0, 3, 20);
    tick();
    kernel::W32(0x300fc, 0x24100);
    car(0, 2, 20);
    tick({.forward=-20.f/128,.flash=true});
    car(0, 3, 20);
    tick();
    game::Telemetry().in_city_map = true;
    tick();
    game::Telemetry().in_city_map = false;
    car(0, 2, 20);
    tick();
    car(0, 20, 10);
    tick();
    car(0, 2, 10);
    tick();
    car(0, 3, 20);
    tick({.camera=true});
    assert(!player::OnFoot());
    car(0, 2, 20);
    tick();

    kernel::W32(0x2d130,kTrafficPool);
    kernel::W16(0x2d12c,kTrafficCount);
    kernel::W16(0x311a4,12);
    for (uint32_t i = 0; i < kTrafficCount; ++i) {
        const auto a = kTrafficPool + i*kTrafficStride;
        const auto m = Scale3{}.World(0, 10, 1.4f, 15+i);
        kernel::W16(a+0x2c,i);
        kernel::W32(a+0xfc,0x24000);
        kernel::W32(a+0x138,0x25000);
        std::memcpy(memory+a+0x34,m.data(),sizeof(m));
        if (i == 12) break;
        const auto p = kPedPool + i*kPedStride;
        kernel::W32(0x33000+4*i,p);
        kernel::W32(p+0x14,0x46e95c);
        std::memcpy(memory+p+0xe4,m.data(),sizeof(m));
    }
    tick({.look_back=true});
    actor_draws = 0;
    media::Render();
    assert(actor_draws == 157 && player::ReplacingEngine(0x36000));
    game::Telemetry().in_game_pause = true;
    tick();
    assert(media::Replaced(0x13000) && media::Replaced(kTrafficPool+0x10));
    game::Telemetry().in_game_pause = false;
    tick({.look_back=true});
    for (uint32_t i = 0; i < kTrafficCount; ++i) {
        const auto a = kTrafficPool + i*kTrafficStride;
        assert(media::Replaced(a+0x10) == (i < 13));
        assert(player::ReplacingTrafficEngine(a) == (i < 8));
        if (i < 12) assert(media::Replaced(kPedPool+i*kPedStride+0x14));
    }
    float mix[2]{};
    media::MixInto(mix,1,2);
    assert(mix[0] == .375f && mix[1] == .375f);
    game::Telemetry().in_city_map = true;
    tick();
    assert(!media::Replaced(kTrafficPool+0x10) && !media::Replaced(kPedPool+0x14));
    assert(!player::ReplacingEngine(0x36000) && !player::ReplacingTrafficEngine(kTrafficPool));
    media::MixInto(mix,1,2);
    assert(mix[0] == .375f && mix[1] == .375f);
    game::Telemetry().in_city_map = false;
    kernel::W32(0x2d130,0x30000);
    kernel::W16(0x2d12c,1);
    kernel::W16(0x311a4,0);

    kernel::W32(0x53891c, 0x31000);
    kernel::W32(0x31000, 0x31100);
    kernel::W32(0x3111c, 0x31200);
    kernel::W16(0x31120, 2);
    memory[0x31201] = 7;
    memory[0x31202] = 13;
    memory[0x31204] = 10;
    kernel::W32(0x5587e0, 0x32000);
    kernel::W16(0x32028, 2);
    kernel::W32(0x3202c, 0x32100);
    put(0x32128, 3.5f);
    put(0x3215c, 16);
    for (int i=0; i<3; ++i) {
        tick({.gas=true});
        assert(player::ReplacingEngine(0x36000) && !player::ReplacingEngine(0x36004));
        float loop[2]{};
        media::MixInto(loop,1,2);
        assert(std::abs(loop[0]) == .0625f && loop[1] == 0);
        assert(memory[0x31201] == 4 && memory[0x31202] == 13 && memory[0x31204] == 5);
        assert(game::safe_mem::ReadF32(0x32128) == .875f && game::safe_mem::ReadF32(0x3215c) == 4);
    }
    memory[0x31204] = 8;
    put(0x3215c, 12);
    tick({.brake=true});
    assert(!player::ReplacingEngine(0x36000));
    float tail[6]{};
    media::MixInto(tail,3,2);
    assert(tail[0] == .125f && tail[2] == -.125f && tail[4] == 0);
    tick({.brake=true});
    media::MixInto(tail,1,2);
    assert(tail[0] == .125f);
    assert(memory[0x31201] == 7 && memory[0x31204] == 8);
    assert(game::safe_mem::ReadF32(0x32128) == 3.5f && game::safe_mem::ReadF32(0x3215c) == 12);
    kernel::W16(0x31120, 0xffff);
    tick({.gas=true, .brake=true});
    assert(memory[0x31201] == 7 && game::safe_mem::ReadF32(0x3215c) == 3);
    kernel::W16(0x31120, 2);
    tick({.gas=true});
    car(0,15,0);
    tick({.look_back=true,.camera=true});
    assert(player::OnFoot() && media::Replaced(0x13000));
    X86Context bike{};
    bike.ecx = kModel;
    bike.esp = kStack;
    submitted.clear();
    vehicle::DrawCarModel(bike,memory);
    assert(bike.esp == kStack+8 && submitted.empty());
    // Walk out of the personal car's selection radius before previewing traffic.
    for (int i=0; i<20; ++i) tick({.gas=true,.camera=true});
    car(-7.9f,8.1f,0);
    tick({.gas=true,.look_back=true,.camera=true});
    car(-7.9f,6.7f,0);
    tick({.look_back=true,.camera=true});
    wall = true;
    tick({.gas=true,.look_back=true,.camera=true});
    wall = false;
    tick({.gas=true});
    cruise = true;
    tick({.gas=true});
    assert(memory[0x31201] == 7 && game::safe_mem::ReadF32(0x3215c) == 12);
    cruise = false;
    tick({.gas=true});
    assert(memory[0x31201] == 4);
    kernel::W32(0x3111c, 0x31300);
    memory[0x31301] = 4;
    lua::Shutdown();
    assert(memory[0x31301] == 4 && game::safe_mem::ReadF32(0x3215c) == 12);
    check_drive_profiles(dir/"car.m3a");
    fs::remove_all(dir);
    std::puts("Traffic impacts and Cruise population checks passed");
}

static void check_player(const fs::path& external = {}, int donor_class = 0) {
    setup_cruise();
    if (!external.empty()) {
        kernel::W32(0x16064, 0x3c000);
        kernel::W32(0x3c004, 2);
        kernel::W32(0x3c008, 0x17000);
        memory[0x53f80c] = 1;
        kernel::W32(0x557eb0, 0x3b000);
        kernel::W16(0x557eb4, 1);
        kernel::W32(0x3b008, donor_class);
        if (donor_class == 6) {
            // Leave the bike's narrower step-out position a clear path to the
            // NPC driver's side instead of spawning it inside the NPC bounds.
            const float x = 10.75f;
            std::memcpy(memory + 0x30058, &x, sizeof(x));
        }
    }
    game::Opt().verbose_logs = true;
    const auto dir = root / "mods/player";
    fs::create_directories(dir);
    if (external.empty()) {
        std::ofstream model(dir / "test.m3a", std::ios::binary);
        const uint32_t header[] = {0x3141334d, 3, 3, 2, 1};
        const uint16_t indices[] = {0,1,2};
        const float uv[6]{};
        const int16_t points[18] = {0,0,0, 4096,0,0, 0,4096,0, 4096,0,0, 8192,0,0, 4096,4096,0};
        const uint32_t pixel = 0xffffffff;
        model.write((const char*)header, sizeof(header));
        model.write((const char*)indices, sizeof(indices));
        model.write((const char*)uv, sizeof(uv));
        model.write((const char*)points, sizeof(points));
        model.write((const char*)&pixel, sizeof(pixel));
        model.close();
        std::ofstream(dir / "short.m3a", std::ios::binary).write((const char*)header, sizeof(header));
        auto bad = read_file(dir / "test.m3a");
        bad[20] = 3;
        std::ofstream(dir / "bad.m3a", std::ios::binary) << bad;
        std::ofstream(dir / "bad.pcm") << "odd";
        std::ofstream(dir / "test.pcm", std::ios::binary).write("\x00\x40\x00\xc0", 4);
        fs::create_symlink(dir / "test.pcm", dir / "link.pcm");
        std::ofstream(dir / "test.rgba", std::ios::binary) << std::string(65536, 'i');
        std::ofstream(dir / "short.rgba", std::ios::binary) << "short";
        std::ofstream(dir / "main.lua") << R"lua(
            local c = mc3.controls
            assert(not c.icon("../test.rgba") and not c.icon("short.rgba"))
            assert(not c.define({actions={{id="bad",pad="start"}}}))
            assert(not c.define({actions={{id="bad",pad="select",native="other"}}}))
            assert(not c.define({actions={{id="bad",pad="select",native="camera",consume=true}}}))
            assert(not c.define({actions={{id="bad",pad="up",native="city_map",radius=.05}}}))
            assert(not c.define({actions={{id="bad",pad="left_stick",native="city_map"}}}))
            assert(not c.define({exclusive=true, actions={{id="bad",pad="select",native="camera"}}}))
            assert(not c.define({actions={{id="bad",pad="select",native="camera",hold_ms=450}}}))
            assert(not c.define({actions={{id="bad",pad="up",native="city_map"},{id="dup",pad="up",consume=true}}}))
            assert(not c.define({actions={{id="bad",pad="left_stick",consume=true}}}))
            assert(not c.define({actions={{id="bad",pad="right_stick",hold_ms=600}}}))
            assert(not c.define({actions={{id="bad",pad="a",consume=true,hold_ms=600}}}))
            assert(not c.define({actions={{id="bad",pad="a",hold_ms=99}}}))
            assert(not c.define({actions={{id="bad",pad="a",hold_ms=5001}}}))
            assert(not c.define({exclusive=true,actions={{id="bad",pad="a",hold_ms=600}}}))
            assert(not c.define({actions={{id="a",pad="x",hold_ms=600},{id="b",pad="x",consume=true}}}))
            assert(not c.define({actions={{id="one",pad="a"},{id="one",pad="b"}}}))
            assert(not c.define({actions={{id="bad",pad="x",gesture=true,radius=.1}}}))
            assert(not c.define({actions={{id="bad",drag=true,gesture=true,radius=.1}}}))
            assert(not c.define({actions={{id="bad",pad="left_stick",continuous=true}}}))
            local icon = assert(c.icon("test.rgba"))
            local layout = assert(c.define({exclusive=true, actions={
                {id="walk", pad="left_stick", x=.2, y=.8, radius=.15, anchor="left", icon=icon},
                {id="use", pad="a", x=.2, y=.8, radius=.08, anchor="right", drag=true},
                {id="swipe", x=.5, y=.15, radius=.08, gesture=true},
                {id="aim", pad="rb", continuous=true, radius=.08},
                {id="navigation", pad="up", native="city_map", hold_ms=450}
            }}))
            assert(not c.use(layout))
            assert(not mc3.actor.load("bad.m3a") and not mc3.actor.load("short.m3a"))
            assert(not mc3.sfx.load("bad.pcm") and not mc3.sfx.load("link.pcm"))
            assert(not mc3.sfx.load("../test.pcm"))
            local model = assert(mc3.actor.load("test.m3a"))
            local sound = assert(mc3.sfx.load("test.pcm"))
            assert(not mc3.actor.draw(model,0,0,0,0) and not mc3.player.cruise())
            assert(not mc3.sfx.play(sound,2) and not mc3.sfx.play(sound,1,17))
            mc3.on("tick", function()
                local p = mc3.player
                local s = p.cruise()
                if not s then return end
                if s.on_foot then
                    local keys = assert(c.use(layout))
                    if keys.use then
                        assert(keys.walk.x > .59 and keys.walk.y > .79 and keys.dx == .5 and keys.dy == -.25)
                        assert(keys.swipe.pressed and not keys.swipe.down and keys.swipe.dx == -.125 and keys.swipe.dy == .25)
                        assert(not keys.aim)
                        print("custom press")
                    else
                        assert(not keys.swipe.pressed and keys.swipe.dx == 0 and keys.swipe.dy == 0)
                    end
                end
                if s.camera then error("release control") end
                if s.look_back then
                    if s.on_foot then
                        if s.flash then
                            local entered = p.enter(true)
                            assert(entered == nil or entered == "personal")
                        else
                            local entered = p.enter()
                            assert(entered == nil or entered == "traffic" or entered == "personal")
                        end
                        c.use(nil)
                    else assert(p.exit()) end
                    return
                end
                if not s.on_foot then return end
                if s.brake then p.cruise({mute_radio = true}) end
                assert(not p.move(13,0,0) and not p.move(10,0,0,4,10))
                local pos = assert(p.move(s.gas and 3 or 0,s.yaw,s.pitch,3.5,s.steer,
                    {jump=s.brake,crouch=s.flash,look_back=s.forward<0,
                     heading=s.gas and math.pi/2 or nil}))
                assert(type(pos.airborne) == "boolean")
                assert(math.abs(pos.aim_origin.y - pos.y - (s.flash and .94 or 1.4)) < .001)
                assert(not p.move(1,0,0))
                assert(not mc3.actor.draw(model,1,0,0,0,0,1,{from_frame=-1}))
                assert(not mc3.actor.draw(model,1,0,0,0,0,1,{blend=1.1}))
                assert(not mc3.actor.draw(model,1,0,0,0,0,1,{pitch=0/0}))
                assert(not mc3.actor.draw(model,1,0,0,0,0,1,{opacity=-.1}))
                assert(mc3.actor.draw(model,.75,pos.x,pos.y,pos.z,0,1,
                    {from_frame=.25,blend=.25,opacity=.5,additive=true,pitch=math.pi/2}))
                assert(not p.ground_y(pos.x, pos.y, pos.z, -1, 3))
                assert(not p.ground_y(pos.x+101, pos.y, pos.z, 3, 10))
                assert(not p.ground_y(pos.x, pos.y, pos.z, 10, 21))
                if s.handbrake then
                    local floor = p.ground_y(pos.x, pos.y, pos.z, 3, 10)
                    assert(floor and math.abs(floor - pos.y) < .001)
                end
                local sprites = mc3.actor.sprites
                assert(not sprites(model,0,0,true,{}))
                assert(not sprites(model,0,0,true,{1,2,3}))
                assert(not sprites(model,0/0,0,true,{1,2,3,1,1,0,1}))
                local too_many = {}
                for i = 1, 513 * 7 do too_many[i] = 1 end
                assert(not sprites(model,0,0,true,too_many))
                assert(not sprites(model,0,0,true,{1,2,3,0,1,0,0}))
                assert(not sprites(model,0,0,true,{1,2,3,1,1,0/0,0}))
                assert(not sprites(model,0,0,true,{1,2,3,1,1,0,0x100000000}))
                assert(not sprites(model,0,0,true,{1,2,3,1,1,0,1, 1,2,3,1,1,0,false}))
                assert(sprites(model,0,0,true,{3,4,5,2,4,0,0x80402010, 0,0,0,1,1,0,0xffffffff}))
                assert(mc3.actor.draw(model,.5,pos.x,pos.y,pos.z))
                assert(not mc3.actor.draw(model,2,0,0,0))
                if s.handbrake then
                    local parked = assert(p.trace(1.5707963,0,50))
                    assert(parked.hit)
                    if parked.vehicle then
                        assert(parked.distance < 1)
                        local hit = assert(p.trace(1.5707963,0,50,0,8,2,7))
                        assert(hit.hit and hit.vehicle and hit.target.x == 10 and hit.target.z == 7)
                        assert(p.stop_traffic(2))
                        assert(not p.stop_traffic_near(10,2,7,13,2))
                        assert(not p.stop_traffic_near(10,2,7,2,31))
                        assert(p.stop_traffic_near(10,2,10,1,2) == 0)
                        assert(p.stop_traffic_near(10,2,7,2,2) == 1)
                    else
                        assert(p.stop_traffic_near(8,2,7,4,2) == 0)
                    end
                    assert(mc3.sfx.play(sound,1,1) and mc3.sfx.play(sound,.5,1))
                end
            end)
        )lua";
    } else {
        fs::copy(external, dir, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
    }
    std::vector<ModInfo> mods(1);
    if (!external.empty()) {
        std::ofstream(dir / "main.lua", std::ios::app) << R"lua(
            mc3.on("tick", function()
                local p = mc3.player
                local s = p.cruise()
                if not s or not s.traffic then return end
                local car = assert(p.traffic()[1])
                assert(car.id == s.traffic_id and car.controlled and not car.held)
                assert(s.profiled and car.profiled and not s.bike and not car.bike)
                assert(p.vehicle_profile("active").vehicle_class == car.vehicle_class)
            end)
        )lua";
    }
    mods[0].folder = "player";
    mods[0].path = dir.string();
    mods[0].has_script = true;
    const auto log = dir.parent_path() / "player.log";
    fs::remove(log);
    lua::LoadAll(mods);
    if (!mods[0].script_loaded) std::fprintf(stderr,"%s",read_file(log).c_str());
    assert(mods[0].script_loaded && lua::HasListeners("tick"));
    X86Context ctx{};
    ctx.esp = kStack;
    uint64_t now_ms = 1000;
    uint8_t native_y = 0;
    auto tick = [&](player::Input input = {}) {
        now_ms += 50;
        if (!external.empty()) {
            input::Pad pad{};
            pad.connected = true;
            // Half of the usable stick range (after the 8% dead zone) walks to the traffic car.
            pad.ly = input.gas ? 17694 : 0;
            pad.analog[1] = input.handbrake ? 255 : 0;
            pad.analog[7] = input.camera ? 255 : 0;
            pad.analog[3] = input.look_back ? 255 : 0;
            auto probe = pad;
            controls::CapturePad(probe, true, now_ms);
            if (controls::CapturePad(pad, true, now_ms)) {
                assert(!pad.ly && !pad.analog[3] && !pad.analog[1] && !pad.analog[7]);
                input = {};
            } else if (controls::Active()) input.look_back = false;
            native_y = pad.analog[3];
        }
        player::Capture(input);
        OnFrameTick(ctx, memory);
        if (!external.empty()) assert(kernel::R32(0x16064) == 0x3c000);
        actor_draws = 0;
        media::Render();
    };
    game::Opt().online_mode = true;
    tick();
    assert(!player::OnFoot() && !controls::Active());
    game::Opt().online_mode = false;
    ground_probe_enabled = false;
    tick();
    tick();
    assert(!player::OnFoot() && !controls::Active());
    const auto waiting = read_file(log);
    assert(waiting.find("no walkable ground") != std::string::npos &&
           waiting.find("no walkable ground") == waiting.rfind("no walkable ground"));
    kernel::W32(0x15018, 2);
    kernel::W32(0x1501c, 0x19000);
    kernel::W32(0x19000, 0x19100);
    kernel::W32(0x19004, 0x19300);
    tick();
    assert(!player::OnFoot());
    memory[0x19265] = 1;
    tick();
    assert(player::OnFoot() && read_file(log).find("wheel contact") != std::string::npos);
    game::Opt().online_mode = true;
    tick();
    assert(!player::OnFoot() && !controls::Active());
    game::Opt().online_mode = false;
    memory[0x19265] = 0;
    ground_probe_enabled = true;
    tick();
    assert(player::OnFoot() && !player::HideVehicle(0x13000) && actor_draws >= 1);
    Matrix34 personal{};
    assert(!player::ParkedFrame(0x13000, personal.data()));
    std::memcpy(personal.data(), memory + 0x14010, sizeof(personal));
    assert(personal[9] == 10 && personal[11] == 10);
    auto parked_intact = [&]() {
        return std::memcmp(memory + 0x14010, personal.data(), sizeof(personal)) == 0;
    };
    auto profile = controls::Active();
    assert(profile && profile->exclusive);
    std::vector<uint8_t> icons;
    const auto uploaded = controls::CopyIcons(0, icons);
    assert(uploaded && icons.size() == 2048 * 256 * 4);
    assert(controls::CopyIcons(uploaded, icons) == uploaded);
    assert(read_file(log).find("actor: first submission") != std::string::npos);
    {
        auto navigation = [&](uint16_t keys, int delta) {
            input::Pad pad{.connected=true, .buttons=keys};
            now_ms += delta;
            assert(controls::CapturePad(pad, true, now_ms));
            return pad.buttons;
        };
        // Only Cruise reserves Select. Other exclusive layouts retain the native Back button.
        assert(navigation(0x20, 5) == (external.empty() ? 0x20 : 0));
        assert(navigation(0x10, 5) == 0x10);
        assert(!navigation(1, 5) && !navigation(1, 449));
        controls::ResetInput();
        assert(!navigation(1, 500) && !navigation(0, 5));
        assert(!navigation(1, 5) && navigation(1, 450) == 0x20);
        assert(!navigation(1, 200) && !navigation(0, 10));
        controls::ResetInput();
    }
    if (external.empty()) {
        assert(icons.front() == 'i');
        assert(controls::Hit(*profile,200,800,2200,1000) == 0);
        assert(controls::Hit(*profile,2000,800,2200,1000) == 1);
        assert(controls::Hit(*profile,1000,500,2200,1000) == -1);
        controls::Touch(profile, 0, true, 3, 4);
        controls::Touch(profile, 1, true);
        controls::Drag(profile, .5f, -.25f);
        controls::Touch(profile, 1, false);
        controls::Touch(profile, 2, true);
        controls::Drag(profile, -.125f, .25f, 2);
        controls::Touch(profile, 2, false);
        controls::Touch(profile, 3, true);
        controls::Touch(profile, 3, false);
        tick();
        assert(read_file(log).find("custom press") != std::string::npos);
        tick();
        input::Pad pad{};
        pad.buttons = 0xff;
        pad.analog[7] = 255;
        pad.ly = 32767;
        assert(controls::CapturePad(pad, true, now_ms) && pad.buttons == 0x30 && !pad.analog[7] && !pad.ly);
        controls::ResetInput();
        assert(!controls::Feedback(profile,0).down);
    }
    assert(!player::IgnoreCollision(0x30024, 0x14000));
    assert(!player::IgnoreProbe(0x14000, 0x30024));
    assert(!player::IgnoreProbe(0x30024, 0x14000));
    assert(!player::IgnoreCollision(0x30024, 0x12345));
    if (external.empty()) assert(first_actor_x == .5f && saw_blended_actor && saw_sprite_batch);
    else assert(actor_draws >= 2);
    Matrix34 view{};
    assert(player::Camera(view.data()) && view[11] > 10 && view[10] > 2);
    auto check_camera = [&](bool enabled) {
        Matrix34 original{};
        std::memcpy(original.data(), memory + 0x2900c, sizeof(original));
        auto call = [&](auto fn, uint32_t object) {
            ctx.ecx = object;
            ctx.esp = kStack - 4;
            fn(ctx, memory);
            assert(ctx.esp == kStack);
        };
        call(sub_002C4230, 0x27000);
        if (enabled) assert(player::Camera(view.data()));
        const auto& expected = enabled ? view : original;
        assert(std::memcmp(memory + ctx.eax, expected.data(), sizeof(view)) == 0);
        call(sub_00138750, 0x28000);
        assert(rendered_view == expected && std::memcmp(memory + 0x2900c, original.data(), sizeof(view)) == 0);
        call(sub_00138750, 0x28100);
        assert(rendered_view == original);
        call(sub_002C4230, 0x27100);
        assert(ctx.eax == 0x2900c);
    };
    check_camera(true);
    auto player_frame = [&](uint32_t object = 0x12000, uint32_t origin = 0) {
        ctx.ecx = object;
        ctx.esp = kStack - 4;
        kernel::W32(ctx.esp, origin);
        sub_002C84D0(ctx, memory);
        assert(ctx.esp == kStack);
        return uint32_t(ctx.eax);
    };
    auto map_frame = [&]() {
        game::aspect_fix::ScopedCityMapDraw map;
        Matrix34 frame{};
        const auto addr = player_frame();
        assert(addr != 0x14010 && addr != 0x2a000 && parked_intact());
        std::memcpy(frame.data(), memory + addr, sizeof(frame));
        return frame;
    };
    auto start_map = map_frame();
    assert(start_map[9] < 10 && start_map[11] == 10 && start_map[8] == 1);
    for (uint32_t caller : {0x6b026, 0x225f68, 0x226913, 0x226fb0, 0x1f3cd})
        assert(player_frame(0x12000, caller) == 0x2a000+sizeof(Matrix34));
    for (uint32_t caller : {0x2c17fb, 0x2c04f9, 0x0}) {
        ctx.esp = kStack-16;
        kernel::W32(ctx.esp, caller);
        kernel::W32(ctx.esp+4, 0x29030);
        kernel::W32(ctx.esp+8, 0x14034);
        sub_0006EE30(ctx,memory);
        assert(ctx.esp == kStack && parked_intact());
        assert(ambient_camera == (caller ? 0x2a024 : 0x29030));
        assert(ambient_player == (caller ? 0x2a024+sizeof(Matrix34) : 0x14034));
    }
    assert(player_frame() == 0x14010);
    {
        game::aspect_fix::ScopedCityMapDraw outer;
        assert(map_frame() == start_map);
        kernel::W32(0x12114, 0x13000);
        assert(player_frame(0x12100) == 0x14010);
        assert(player_frame() != 0x14010);
    }
    assert(player_frame() == 0x14010);
    const float first_camera_x = view[9];
    memory[0x27068] = 1;
    check_camera(false);
    memory[0x27068] = 0;
    ctx.ecx = kModel;
    ctx.esp = kStack;
    submitted.clear();
    std::memcpy(memory + kPart, wheel.data(), sizeof(wheel));
    caller = 0xE9450;
    vehicle::DrawCarModel(ctx, memory);
    assert(ctx.esp == kStack + 8 && ctx.eax == 42 && submitted.size() == 1 &&
           submitted.front() == wheel);
    ctx.esp = kStack;
    const float wall_z = view[11];
    wall = true;
    tick({.gas=true, .handbrake=true});
    assert(read_file(log).find("player.camera: city=1 view=1") != std::string::npos);
    assert(read_file(log).find("player.move: wall") != std::string::npos);
    check_camera(true);
    assert(game::safe_mem::ReadF32(0x1403c) == 10 && parked_intact() && !player::OwnsTraffic(0x30000));
    wall = false;
    float mix[4096]{};
    media::MixInto(mix,2048,2);
    if (external.empty()) assert(mix[0] == .25f && mix[1] == .25f && mix[2] == -.25f && mix[4] == 0);
    else {
        // A tap can start an animation that plays its sound at a later keyframe.
        auto audible = [&] { return std::any_of(std::begin(mix), std::end(mix), [](float v) { return v != 0; }); };
        for (int i = 0; i < 10 && !audible(); ++i) {
            tick();
            media::MixInto(mix, 2048, 2);
        }
        assert(audible());
    }
    if (external.empty()) {
        for (int i = 0; i < 8; ++i) tick({.handbrake=true});
        assert(player::OwnsTraffic(0x30000));
    }
    seam = true;
    if (!external.empty()) for (int i = 0; i < 4; ++i) tick({.gas=true});
    tick({.gas=true});
    seam = false;
    check_camera(true);
    const float seam_z = view[11];
    assert(seam_z < wall_z - .1f && parked_intact());
    const auto moved_map = map_frame();
    assert(moved_map[11] < start_map[11] - .1f && player_frame() == 0x14010);
    if (external.empty()) assert(moved_map[6] < -.999f && std::abs(moved_map[8]) < .001f);
    if (external.empty()) {
        ground_probe_enabled = false;
        tick({.gas=true});
        check_camera(true);
        assert(std::abs(view[11] - seam_z) < .001f && parked_intact());
        ground_probe_enabled = true;
        side_wall = true;
        tick({.steer=2,.gas=true});
        side_wall = false;
        check_camera(true);
        assert(std::abs(view[9] - (first_camera_x)) < .001f);
        assert(view[11] < seam_z - .1f && parked_intact());
        const float height = view[10];
        tick({.brake=true});
        check_camera(true);
        assert(view[10] > height + .1f);
        if (external.empty()) {
            assert(player::RadioMuted() && game::mods::radio::ShouldMuteNativeMusic());
            float discard[4096]{};
            media::MixInto(discard, 2048, 2);
            float muted[256]{};
            media::MixInto(muted, 128, 2);
            assert(std::all_of(std::begin(muted), std::end(muted), [](float v) { return v == 0; }));
        }
        for (int i = 0; i < 20; ++i) tick();
        check_camera(true);
        assert(view[10] == height && !player::RadioMuted());
        tick({.forward=-1, .flash=true});
        check_camera(true);
        assert(view[10] < height && view[8] < 0);
        tick();
        // Legacy direct entry still works beside the personal car, and exit keeps it parked.
        tick({.look_back=true, .flash=true});
        assert(!player::OnFoot() && !player::HasHiddenVehicle() && player::RadioMuted() == false);
        tick();
        tick({.look_back=true});
        assert(player::OnFoot() && player::Camera(view.data()) && parked_intact());
        check_camera(true);
    }
    // Walk alongside traffic so the nearest accessible vehicle is the traffic car.
    for (int i = 0; i < (external.empty() ? 20 : 36); ++i) tick({.gas=true});
    check_camera(true);
    assert(parked_intact());
    tick({.gas=!external.empty(), .look_back=true});
    // Real mods target a door, auto-walk toward it, and enter once ready.
    for (int i = 0; i < 180 && player::OnFoot(); ++i) tick();
    assert(!player::OnFoot() && player::HideVehicle(0x13000) && !player::Camera(view.data()));
    {
        game::aspect_fix::ScopedCityMapDraw map;
        assert(player_frame() == 0x14010);
    }
    {
        Matrix34 saved{}, source{}, expected = wheel;
        assert(player::ParkedFrame(0x13000, saved.data()) && saved == personal);
        std::memcpy(source.data(), memory + 0x14010, sizeof(source));
        assert(source[11] == 7);
        expected[9] += saved[9] - source[9];
        expected[11] += saved[11] - source[11];
        submitted.clear();
        caller = 0xE9450;
        X86Context draw_ctx{};
        draw_ctx.esp = kStack;
        draw_ctx.ecx = kModel;
        vehicle::DrawCarModel(draw_ctx, memory);
        assert(draw_ctx.esp == kStack + 8 && draw_ctx.eax == 42);
        assert(submitted.size() == 2 && submitted.front() == expected && submitted.back() == wheel);
        assert(std::memcmp(memory + kPart, wheel.data(), sizeof(wheel)) == 0);
        assert(std::memcmp(memory + kPacked, wheel.data(), sizeof(wheel)) == 0);
    }
    check_camera(false);
    if (external.empty()) assert(!controls::Active());
    else assert(controls::Active() && !controls::Active()->exclusive);
    input::Pad held{};
    held.connected = true;
    held.analog[external.empty() ? 7 : 3] = 255;
    assert(!controls::CapturePad(held, true, now_ms) && !held.analog[7] && !held.analog[3]);
    controls::CapturePad(held, true, now_ms);
    held.analog[7] = 255;
    assert(!controls::CapturePad(held, true, now_ms) && held.analog[7] == 255);
    if (!external.empty()) {
        held.analog[3] = 255;
        held.ly = 23000;
        assert(!controls::CapturePad(held, true, now_ms) && !held.analog[3] && held.ly == 23000 && held.analog[7]);
        controls::ResetInput();
        controls::CapturePad(held, true, now_ms);
        assert(!held.analog[3]);
    }
    controls::Touch(profile, 0, true);
    assert(!controls::Feedback(profile,0).down);
    assert(player::OwnsTraffic(0x30000) && player::IgnoreCollision(0x14000,0x30024));
    assert(!player::IgnoreCollision(0x14000,0x12345));
    assert(game::safe_mem::ReadF32(0x1403c) == 7);
    if (!external.empty()) {
        // Give the live donor body valid road contacts and mass. The real CJ
        // script must switch to the NPC car's profile and release its entry hold.
        const float mass = 250;
        std::memcpy(memory + 0x17004, &mass, sizeof(mass));
        memory[0x19265] = memory[0x19465] = 1;
        constexpr uint32_t sleep = 0x3c000;
        kernel::W32(0x16064, sleep);
        kernel::W32(sleep + 4, 2);
        kernel::W32(sleep + 8, 0x17000);
        kernel::W32(sleep + 0xc, 12);
        kernel::W32(sleep + 0x10, 24);
        std::memcpy(memory + 0x1705c, memory + 0x14010, sizeof(Matrix34));
        const float one = 1, half = .5f, quarter = .25f;
        std::memcpy(memory + 0x447c1c, &one, sizeof(one));
        std::memcpy(memory + 0x447c18, &half, sizeof(half));
        std::memcpy(memory + 0x447e68, &quarter, sizeof(quarter));
        kernel::W32(0x8c92c, 0x8c78c);
        kernel::W32(0x8c930, 0x8c7f0);
        kernel::W32(0x8c934, 0x8c858);
        kernel::W32(0x8c938, 0x8c8c1);
        kernel::W16(0x14008, 3);
        memory[0x23003] = 2;
        drive_activations = 0;
        assert(player::DrivingProfiledCar() && !player::DrivingBike(donor_class == 6));
        auto drive_speed = [&] { return -game::safe_mem::ReadF32(0x1704c); };
        // phSimulator only visits active phLevel slots and skips asleep bodies
        // (sub_0029D2C0, branches 0029D383 and 0029D460). Velocity alone must
        // not let this fixture report movement for an inactive donor.
        auto integrate = [&] {
            const float before = game::safe_mem::ReadF32(0x1403c);
            if (memory[0x23003] == 1 && kernel::R32(sleep + 4) == 1) {
                const float next = before + game::safe_mem::ReadF32(0x1704c) * .05f;
                std::memcpy(memory + 0x1403c, &next, sizeof(next));
            }
            return before - game::safe_mem::ReadF32(0x1403c);
        };
        tick();
        assert(!drive_activations && memory[0x23003] == 2 && kernel::R32(sleep + 4) == 2);
        for (int i = 0; i < 2; ++i) {
            const float before = drive_speed();
            tick({.gas=true, .throttle=.5f});
            assert(!player::OnFoot() && player::OwnsTraffic(0x30000));
            assert(controls::Active() && !controls::Active()->exclusive);
            assert(player::DrivingProfiledCar() && player::HasDriveRotation(0x17000));
            assert(drive_speed() > before && game::safe_mem::ReadF32(0x300e0) == drive_speed());
            assert(game::safe_mem::ReadF32(0x17034) < 0);
            assert(drive_activations == 1 && memory[0x23003] == 1 &&
                   kernel::R32(sleep + 4) == 1 && integrate() > 0);
            assert(!kernel::R32(sleep + 0xc) && !kernel::R32(sleep + 0x10) &&
                   game::safe_mem::ReadF32(sleep + 0x3c) == 1);
        }
        tick({.steer=.5f, .gas=true, .throttle=.5f});
        float turn[3]{};
        assert(player::AdjustDriveRotation(0x17000, .05f, turn) && turn[1] < 0);
        const float moving = drive_speed();
        tick({.brake=true, .brake_pressure=.5f});
        assert(drive_speed() < moving && !player::OnFoot() && player::OwnsTraffic(0x30000));
    }
    tick();
    if (external.empty()) {
        tick({.look_back=true});
    } else {
        const auto overlay = controls::Active();
        assert(overlay && !overlay->exclusive && overlay->actions.size() == 3);
        const auto& action = overlay->actions.front();
        assert(action.icon >= 0 && action.radius > 0 && !action.hold_ms);
        auto poll = [&](uint16_t buttons, int delta) {
            input::Pad pad{.connected=true, .buttons=buttons};
            now_ms += delta;
            controls::CapturePad(pad,true,now_ms);
            return pad;
        };
        auto select = poll(0x20,10);
        assert(!select.buttons && select.analog[4] && !select.analog[3]);
        tick();
        assert(!player::OnFoot());
        assert(!poll(1,10).buttons && !poll(0,200).buttons);
        assert(!poll(1,10).buttons && !poll(1,449).buttons);
        assert(poll(1,1).buttons==0x20 && poll(1,1).buttons==0x20);
        assert(!poll(1,160).buttons && poll(0x10,20).buttons==0x10);
        tick({.look_back=true});
        assert(!native_y && player::OnFoot() && controls::Active() == profile);
        tick({.look_back=true});
        assert(player::OnFoot());
        // Let the step-out and door close finish before requesting re-entry.
        for (int i = 0; i < 60; ++i) tick();
        tick({.look_back=true});
        assert(player::OnFoot() && controls::Active() == profile);
        for (int i = 0; i < 180 && player::OnFoot(); ++i) tick({.look_back=true});
        assert(!player::OnFoot() && controls::Active() == overlay);
        // A held entry press must not exit through the new layout.
        for (int i = 0; i < 16; ++i) tick({.look_back=true});
        tick();
        assert(!native_y && !player::OnFoot());
        for (int i = 0; i < 60; ++i) tick();
        assert(controls::Active() == overlay && !player::OnFoot());
        for (auto [w,h] : {std::pair{640,360}, {1024,768}, {1920,1080}, {2460,1080}}) {
            auto b = action.Bounds(w,h);
            assert(b.r >= 22 && b.y >= b.r && b.y + b.r <= h && b.x == w*.5f);
            assert(controls::Hit(*overlay, w*.5f, h*.075f, w, h) == 0);
        }
        // A complete tap between frames must survive until the next Lua tick.
        controls::Touch(overlay, 0, true);
        assert(controls::Feedback(overlay, 0).down);
        controls::Touch(overlay, 0, false);
        tick();
        assert(controls::Active() == profile);
        for (int i = 0; i < 60; ++i) tick();
        assert(player::OnFoot());
    }
    assert(player::OnFoot() && player::Camera(view.data()) && view[9] < 10);
    check_camera(true);
    const float start_z = view[11];
    for (int i = 0; i < (external.empty() ? 90 : 160); ++i) tick({.gas=true});
    check_camera(true);
    assert(view[11] < start_z - 10);
    const auto frozen_view = view;
    const auto frozen_draws = actor_draws;
    auto& tel = game::Telemetry();
    tel.in_game_pause = true;
    tel.ui_context = static_cast<uint8_t>(game::UiContext::MainMenu);
    memory[0x27068] = 1;
    for (int i = 0; i < 3; ++i) {
        tick({.gas=true, .look_back=true});
        check_camera(true);
        assert(view == frozen_view && frozen_draws > 0 && actor_draws == frozen_draws);
        assert(player::OnFoot() && !controls::Active());
    }
    tel.in_city_map = true;
    tick();
    check_camera(false);
    assert(!actor_draws);
    tel.in_city_map = false;
    tel.in_save_screen = true;
    tick();
    check_camera(false);
    assert(!actor_draws);
    tel.in_save_screen = false;
    tel.in_game_pause = false;
    kernel::W32(0x557ed0, 0x37000);
    kernel::W32(0x37004, 2);
    tick();
    check_camera(true);
    assert(actor_draws == frozen_draws && view == frozen_view);
    kernel::W32(0x557ed0, 0);
    memory[0x27068] = 0;
    tel.ui_context = static_cast<uint8_t>(game::UiContext::Gameplay);
    tick();
    assert(player::Camera(view.data()) && view[9] < 10);
    assert(controls::Active());
    game::Telemetry().in_city_map = true;
    tick();
    check_camera(false);
    assert(!controls::Active() && player::OnFoot());
    game::Telemetry().in_city_map = false;
    tick();
    assert(controls::Active());
    if (external.empty()) {
        // Far from the personal car, direct entry cannot spawn or teleport into it.
        tick({.look_back=true, .flash=true});
        check_camera(true);
        assert(player::OnFoot() && !player::HasHiddenVehicle() && parked_intact());
        const float camera_z = view[11];
        ground_probe_y += .28f;
        for (int i = 0; i < 120; ++i) tick({.gas=true});
        check_camera(true);
        assert(view[11] < camera_z - 17 && parked_intact());
        assert(std::abs(view[10] - (ground_probe_y + 1.4f + std::sin(.12f) * 3.5f)) < .001f);
    }
    if (!external.empty()) {
        for (int i = 0; i < 17; ++i) {
            tick({.camera=true});
            for (int j = 0; j < 36; ++j) {
                tick({.handbrake=true});
                assert(actor_draws >= 2);
                float audio[4800]{};
                media::MixInto(audio,2400,2);
            }
        }
        const auto external_log = read_file(log);
        assert(external_log.find("CJ entered vehicle: traffic") != std::string::npos &&
               external_log.find("CJ entered vehicle: parked") == std::string::npos);
        std::puts("External player mod checks passed");
    }
    assert(read_file(log).find("[ERROR]") == std::string::npos);
    if (external.empty()) {
        tick({.camera=true});
        assert(!player::OnFoot() && !player::OwnsTraffic(0x30000) && !controls::Active());
        assert(read_file(log).find("release control") != std::string::npos);
    }
    for (auto* blocked : {&cruise,&race,&replay}) {
        *blocked = true;
        tick();
        assert(!player::OnFoot() && !actor_draws && !player::HideVehicle(0x13000));
        *blocked = false;
    }
    kernel::W32(0x10510, 2);
    tick();
    assert(!player::OnFoot());
    kernel::W32(0x10510, 1);
    kernel::W32(0x53f2d4, 1);
    tick();
    assert(!player::OnFoot());
    kernel::W32(0x53f2d4, 2);
    tick();
    assert(player::OnFoot());
    lua::Shutdown();
    assert(!player::OnFoot() && !player::HasHiddenVehicle() && !player::OwnsTraffic(0x30000));
    assert(!camera_allocated);
    assert(!controls::Active());
    float empty[2]{};
    media::MixInto(empty,1,2);
    assert(!empty[0] && !empty[1]);
    fs::remove_all(dir);
}

int main(int argc, char** argv) {
    auto path = (fs::temp_directory_path() / "mc3-sdk-XXXXXX").string();
    if (!mkdtemp(path.data())) return 1;
    root = path;
    check_draw();
    check_lua();
    check_cars();
    check_cars("modsdk/tests/fixtures/vehicle-attachments");
    if (const auto* external = std::getenv("MC3_TEST_CAR")) check_cars(external);
    check_parked_body();
    check_traffic();
    check_player();
    if (const auto* external = std::getenv("MC3_TEST_PLAYER")) {
        check_player(external);
        check_player(external, 6);
    }
    for (int i = 1; i < argc; ++i) {
        uint32_t mesh = 0;
        assert(world::LoadMesh(argv[i], mesh) && mesh);
    }
    fs::remove_all(root);
    std::puts("SDK preview checks passed");
}
