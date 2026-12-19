#include "game/aspect_fix.h"
#include "game/cheats_hook.h"
#include "game/guest_mem_safe.h"
#include "game/touch_context.h"
#include "game/ui_aspect_rules.h"

#include <cstdint>

#include "cpu/x86_context.h"

// Thin strong wrappers overriding generated X86_WEAK_FUNC symbols for:
//  - True ultrawide HOR+ 3D cameras (pixel aspect ratio sync)
//  - Un-stretched 2D GUI / HUD / Flash / minimap rendering
//  - Native pass-through Bink FMV playback (bypassing 2D HUD pillarbox mapping)
//  - Fullscreen fade and post-FX preservation

// 1. Display mode setup -> sync MC3D pixel aspect ratio [0x004B4E88] to host Aspect().
extern "C" void __imp__sub_002D2290(X86Context& ctx, uint8_t* base);
extern "C" void sub_002D2290(X86Context& ctx, uint8_t* base) {
    __imp__sub_002D2290(ctx, base);
    game::aspect_fix::SyncPixelAspect();
}

// 2. gfxViewport::SetWindow -> keep [0x004B4E88] synced + map minimap sub-viewport X/W.
extern "C" void __imp__sub_002D4F10(X86Context& ctx, uint8_t* base);
extern "C" void sub_002D4F10(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::AdjustSetWindowArgs(ctx);
    __imp__sub_002D4F10(ctx, base);
}

// 3. 2D GUI / Flash / HUD Ortho viewport initializer (all 6 callers are pure 2D UI).
extern "C" void __imp__sub_000D3690(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D3690(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedUiOrtho guard;
    __imp__sub_000D3690(ctx, base);
}

// 4. gfxViewport::Ortho -> pillarbox full-screen 2D UI ortho bounds when inside sub_000D3690.
extern "C" void __imp__sub_002D4D30(X86Context& ctx, uint8_t* base);
extern "C" void sub_002D4D30(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::AdjustOrthoArgs(ctx);
    __imp__sub_002D4D30(ctx, base);
}

// 5. Bink FMV renderer (intro, story, tutorial, reward videos) -> native pass-through + FMV active heartbeat.
extern "C" void __imp__sub_0015AF30(X86Context& ctx, uint8_t* base);
extern "C" void sub_0015AF30(X86Context& ctx, uint8_t* base) {
    game::NotifyFmvFrame();
    game::aspect_fix::ScopedFullScreenBypass guard;
    __imp__sub_0015AF30(ctx, base);
}

extern "C" void __imp__sub_00363950(X86Context& ctx, uint8_t* base);
extern "C" void sub_00363950(X86Context& ctx, uint8_t* base) {
    game::NotifyFmvFrame();
    game::aspect_fix::ScopedFullScreenBypass guard;
    __imp__sub_00363950(ctx, base);
}

// 6. Minimap / radar screen sub-viewports -> keep local radar 1:1 circular; city map stays full-width.
extern "C" void __imp__sub_000B9210(X86Context& ctx, uint8_t* base);
extern "C" void sub_000B9210(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedMinimapSubViewport guard(ctx.ecx);
    __imp__sub_000B9210(ctx, base);
}

extern "C" void __imp__sub_000BA210(X86Context& ctx, uint8_t* base);
extern "C" void sub_000BA210(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedMinimapSubViewport guard(0u);
    __imp__sub_000BA210(ctx, base);
}

// 6b. Minimap / radar renderers -> map alpha-only D3DDevice_Clear rect to 1:1 circular local radar bounds.
extern "C" void __imp__sub_000C3660(X86Context& ctx, uint8_t* base);
extern "C" void sub_000C3660(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedMinimapClear guard(ctx.ecx);
    game::aspect_fix::ScopedCityMapDraw map_guard;
    __imp__sub_000C3660(ctx, base);
}

extern "C" void __imp__sub_000C3E70(X86Context& ctx, uint8_t* base);
extern "C" void sub_000C3E70(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedMinimapClear guard(0u);
    game::aspect_fix::ScopedCityMapDraw map_guard;
    __imp__sub_000C3E70(ctx, base);
}

// 6c. Full City Map outer renderers -> exempt map tiles/markers from 3D world skip.
extern "C" void __imp__sub_000C4530(X86Context& ctx, uint8_t* base);
extern "C" void sub_000C4530(X86Context& ctx, uint8_t* base) {
    game::cheats::NoteCityMapRendered();
    game::aspect_fix::ScopedCityMapDraw map_guard;
    __imp__sub_000C4530(ctx, base);
}

// 7. HUD sprite helpers that divide width by [0x004B4E88] -> prevent double horizontal squish.
extern "C" void __imp__sub_000D1CB0(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D1CB0(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedRefPixelAspect guard;
    __imp__sub_000D1CB0(ctx, base);
}

extern "C" void __imp__sub_0017E1A0(X86Context& ctx, uint8_t* base);
extern "C" void sub_0017E1A0(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedRefPixelAspect guard;
    __imp__sub_0017E1A0(ctx, base);
}

// 8. Post-FX / offscreen-copy blitters -> keep full edge-to-edge ultrawide coverage.
extern "C" void __imp__sub_00093C80(X86Context& ctx, uint8_t* base);
extern "C" void sub_00093C80(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedFullScreenBypass guard;
    __imp__sub_00093C80(ctx, base);
}

extern "C" void __imp__sub_00093D32(X86Context& ctx, uint8_t* base);
extern "C" void sub_00093D32(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedFullScreenBypass guard;
    __imp__sub_00093D32(ctx, base);
}

extern "C" void __imp__sub_001C23E0(X86Context& ctx, uint8_t* base);
extern "C" void sub_001C23E0(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedFullScreenBypass guard;
    __imp__sub_001C23E0(ctx, base);
}

// 9. hudIndicator::GetPos ("selectOn" / "hud_messageOn_%s_x") -> shift top-left roaming prompt left.
extern "C" void __imp__sub_000D0E70(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D0E70(X86Context& ctx, uint8_t* base) {
    const uint32_t obj_va = ctx.ecx;
    const uint32_t out_xy_va = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    __imp__sub_000D0E70(ctx, base);
    game::aspect_fix::AdjustHudIndicatorPos(obj_va, out_xy_va);
}

// 10. hudHud::GetAnchorPos -> move localMap (1) anchor to top when Radar on Top is active.
extern "C" void __imp__sub_000B7080(X86Context& ctx, uint8_t* base);
extern "C" void sub_000B7080(X86Context& ctx, uint8_t* base) {
    const uint32_t hud_va = ctx.ecx;
    const int32_t anchor_idx = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 0x04u, 0u));
    const uint32_t out_x_va = game::safe_mem::Read32(ctx.esp + 0x08u, 0u);
    const uint32_t out_y_va = game::safe_mem::Read32(ctx.esp + 0x0Cu, 0u);
    __imp__sub_000B7080(ctx, base);
    game::aspect_fix::AdjustHudAnchorPos(hud_va, anchor_idx, out_x_va, out_y_va);
}

// 11. hudHud::Update + hudHud::Draw -> keep HUD widget screen coordinates & radar viewport synced live.
extern "C" void __imp__sub_000B6C20(X86Context& ctx, uint8_t* base);
extern "C" void sub_000B6C20(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::SyncHudTouchLayout(ctx, base, ctx.ecx);
    __imp__sub_000B6C20(ctx, base);
}

extern "C" void __imp__sub_000B6D00(X86Context& ctx, uint8_t* base);
extern "C" void sub_000B6D00(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::SyncHudTouchLayout(ctx, base, ctx.ecx);
    __imp__sub_000B6D00(ctx, base);
    game::cheats::DrawNativeHudQuickChat(ctx, base);
}

// 12. Speedometer cluster widgets -> apply local 1:1 circular aspect scale around anchor 0 only
//     (leaves all other HUD elements and Flash menus full-width 20:9).
extern "C" void __imp__sub_000DA500(X86Context& ctx, uint8_t* base);
extern "C" void sub_000DA500(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, true);
    __imp__sub_000DA500(ctx, base);
}

extern "C" void __imp__sub_000D5BF0(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D5BF0(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, true);
    __imp__sub_000D5BF0(ctx, base);
}

extern "C" void __imp__sub_000D3C20(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D3C20(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, true);
    __imp__sub_000D3C20(ctx, base);
}

extern "C" void __imp__sub_000D61D0(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D61D0(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, false);
    __imp__sub_000D61D0(ctx, base);
}

extern "C" void __imp__sub_000D4A50(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D4A50(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, false);
    __imp__sub_000D4A50(ctx, base);
}

extern "C" void __imp__sub_000D4440(X86Context& ctx, uint8_t* base);
extern "C" void sub_000D4440(X86Context& ctx, uint8_t* base) {
    game::aspect_fix::ScopedSpeedoAspect guard(ctx, base, ctx.ecx, false);
    __imp__sub_000D4440(ctx, base);
}
