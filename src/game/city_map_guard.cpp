#include "game/city_map_guard.h"

#include <atomic>
#include <cstdint>

#include "cpu/x86_context.h"
#include "game/aspect_fix.h"
#include "game/mod_world.h"

namespace game {
namespace city_map_guard {

namespace {

std::atomic<uint64_t> g_skipped_passes{0};

}  // namespace

uint64_t SkippedPassCount() { return g_skipped_passes.load(std::memory_order_relaxed); }

void NoteSkippedPass() { g_skipped_passes.fetch_add(1u, std::memory_order_relaxed); }

void ResetSkipCount() { g_skipped_passes.store(0u, std::memory_order_relaxed); }

}  // namespace city_map_guard
}  // namespace game

#define SKIP_PASS_WHEN_MAP(name, esp_pop)                                    \
    extern "C" void __imp__##name(X86Context& ctx, uint8_t* base);           \
    extern "C" void name(X86Context& ctx, uint8_t* base) {                   \
        if (game::aspect_fix::ShouldSkipWorldForCityMap()) {                 \
            game::city_map_guard::NoteSkippedPass();                        \
            ctx.esp += (esp_pop);                                            \
            return;                                                          \
        }                                                                    \
        __imp__##name(ctx, base);                                            \
    }

// Inside sub_0009B360 (cityLevel::Render): keep camera/viewport setup (sub_000E3AF0, sub_002D47C0,
// sub_00044650) intact, and skip all heavy CPU traversal & 3D render passes behind the fullscreen map.
SKIP_PASS_WHEN_MAP(sub_000A1140, 12u)  // cityPVS::Update (ret 0x08)
SKIP_PASS_WHEN_MAP(sub_00097A30, 12u)  // city lighting/shadow prep (ret 0x08)
SKIP_PASS_WHEN_MAP(sub_00092960, 4u)   // 18-system 3D city/prop/envmap pass loop (ret)
SKIP_PASS_WHEN_MAP(sub_0021F1D0, 4u)   // secondary 3D world pass (ret)

// Inside sub_002BE8E0 (main frame renderer): skip racer pre/post passes and 3D prop/effect loop.
SKIP_PASS_WHEN_MAP(sub_001E4F20, 4u)   // racer pre-draw pass (ret)
SKIP_PASS_WHEN_MAP(sub_001E4F50, 4u)   // racer post-draw pass (ret)

// 3D prop/effect list draw pass (ret 0x04); also draws native modModel collectibles right after game props.
extern "C" void __imp__sub_0021E110(X86Context& ctx, uint8_t* base);
extern "C" void sub_0021E110(X86Context& ctx, uint8_t* base) {
    if (game::aspect_fix::ShouldSkipWorldForCityMap()) {
        game::city_map_guard::NoteSkippedPass();
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0021E110(ctx, base);
    game::mods::world::RenderNativeModMeshes(ctx, base);
}
