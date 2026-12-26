#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "game/guest_mem_safe.h"
#include "game/mod_log.h"
#include "game/mod_lua.h"
#include "game/mod_scale.h"
#include "game/mod_world.h"
#include "game/touch_context.h"
#include "host.h"

namespace fs = std::filesystem;
using namespace game::mods;

static fs::path root;
static uint8_t memory[6 << 20];
static bool cruise, race, replay, reflection;
static uint32_t caller;
static std::vector<Matrix34> submitted;
static std::string native_log;

fs::path app::ExeDir() { return root; }
void host::ShowModMessageDialog(const std::string&, const std::string&) {}
void host::ShowModToast(const std::string&) {}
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
}
namespace online { bool IsInOnlineRaceSession() { return race; } }
namespace game::cheats {
bool IsOnlineCruiseActive() { return cruise; }
bool IsNativeReplayPlaybackActive() { return replay; }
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
    std::ofstream(mods / "alpha/main.lua") << R"lua(
        assert(mc3.version == '0.1.6' and mc3.car.get_scale().x == 1)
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
            assert(mc3.world.load_obj('test.obj'))
            local old = assert(mc3.world.spawn_mesh(id, 0, 0, 0, 0.01))
            assert(mc3.world.remove_mesh(old))
            assert(not mc3.world.spawn_mesh_scaled(id, 0, 0, 0, 1, math.huge, 1))
            local inst = assert(mc3.world.spawn_mesh_scaled(id, 0, 0, 0, 2, 3, 4))
            assert(mc3.world.set_mesh_scale(inst, 0.01, 1, 1))
            assert(not mc3.world.set_mesh_scale(inst, 1, 1, 0/0))
            assert(not mc3.world.set_mesh_scale(old, 1, 1, 1))
            assert(mc3.car.set_scale(2, 3, 4))
            mc3.log('ready')
        end)
        mc3.menu.add_button('Check', function()
            mc3.menu.add_button('Second', function() end)
            error('button failure')
        end)
        mc3.on('tick', function() error('tick failure') end)
    )lua";
    Init();
    TriggerMainMenuButton(0);
    FireEvent("tick");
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
    assert(vehicle::GetScale().x == 1);
    const auto beta = mods / "beta.log";
    fs::resize_file(beta, 1 << 20);
    WriteModLog((mods / "beta").string(), logx::Level::Info, "restart");
    assert(read_file(beta) == "[INFO] restart\n");
    WriteModLog((mods / "beta").string(), logx::Level::Warn, std::string(10000, 'x'));
    assert(fs::file_size(beta) < 8300 && read_file(beta).find("[truncated]") != std::string::npos);
}

int main(int argc, char** argv) {
    auto path = (fs::temp_directory_path() / "mc3-sdk-XXXXXX").string();
    if (!mkdtemp(path.data())) return 1;
    root = path;
    check_draw();
    check_lua();
    for (int i = 1; i < argc; ++i) {
        uint32_t mesh = 0;
        assert(world::LoadMesh(argv[i], mesh) && mesh);
    }
    fs::remove_all(root);
    std::puts("SDK preview checks passed");
}
