#include "game/city_map_guard.h"
#include "game/cheats_hook.h"
#include "game/city_detail.h"
#include "game/guest_mem_safe.h"
#include "common/options.h"
#include <cstring>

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

// cityPVS::Update passes (view, radius) to the circular visibility table
// builder. Only change the by-value radius; leave the game's adaptive range
// and the distance cached by the builder independent of the user's preset.
extern "C" void __imp__sub_000A0CC0(X86Context&, uint8_t*);
extern "C" void sub_000A0CC0(X86Context& ctx, uint8_t* base) {
    const auto mode = game::cheats::BetaFeaturesActive() ? game::Opt().draw_distance : 1u;
    if ((mode == 2u || mode == 3u) && !game::aspect_fix::ShouldSkipWorldForCityMap() &&
        game::safe_mem::CanAccess(ctx.esp, 12u)) {
        const auto caller = X86_MEM32(ctx.esp);
        if (caller == 0xA18B0u || caller == 0xA1933u || caller == 0xA19AAu) {
            float radius, cell;
            const uint32_t bits = X86_MEM32(ctx.esp + 8u);
            const uint32_t grid = X86_MEM32(0x004B01A4u);
            std::memcpy(&radius, &bits, sizeof(radius));
            std::memcpy(&cell, &grid, sizeof(cell));
            radius = game::city_detail::Radius(mode, radius, cell);
            uint32_t scaled;
            std::memcpy(&scaled, &radius, sizeof(scaled));
            X86_MEM32(ctx.esp + 8u) = scaled;
        }
    }
    __imp__sub_000A0CC0(ctx, base);
}

// This pass walks the city's visible object list at PVS + 0x1024.
extern "C" void __imp__sub_0009F590(X86Context&, uint8_t*);
extern "C" void sub_0009F590(X86Context& ctx, uint8_t* base) {
    const auto mode = game::cheats::BetaFeaturesActive() ? game::Opt().draw_distance : 1u;
    const game::city_detail::DrawScope scope(static_cast<uint8_t>(mode));
    __imp__sub_0009F590(ctx, base);
}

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
