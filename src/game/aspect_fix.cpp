#include "game/aspect_fix.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "common/aspect.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "game/render_accuracy_internal.h"
#include "game/touch_context.h"
#include "game/ui_aspect_rules.h"
#include "image_symbols.h"
#include "kernel/kernel.h"

extern "C" void sub_000B9210(X86Context& ctx, uint8_t* base);
extern "C" void sub_002D4520(X86Context& ctx, uint8_t* base);

namespace game {
namespace aspect_fix {

namespace {

constexpr float kAspect16x9 = 16.0f / 9.0f;
constexpr float kAspect4x3  = 4.0f / 3.0f;
constexpr float kAspectEps  = 0.005f;

thread_local int tl_fs_bypass_depth  = 0;
thread_local int tl_ui_ortho_depth   = 0;
thread_local int tl_minimap_vp_depth = 0;
thread_local int tl_minimap_clear_depth = 0;
thread_local int tl_city_map_draw_depth = 0;
thread_local int tl_ref_par_depth    = 0;

struct LocalAspectState {
    bool active = false;
    float pivot_x = 0.0f;
    float sx = 1.0f;
};
thread_local LocalAspectState tl_local_aspect{};

std::atomic<float> g_last_logged_aspect{0.0f};
std::atomic<bool>  g_logged_ui_ortho{false};
std::atomic<float> g_speedo_pivot_x{0.0f};

struct AspectMetrics {
    uint32_t guest_w = 0;
    uint32_t guest_h = 0;
    float host_aspect = kAspect16x9;
    float ui_ref_aspect = kAspect16x9;
    float host_par = 1.0f;
    float ref_par = 1.0f;
    float ui_sx = 1.0f;
    float ui_x_pad = 0.0f;
    bool ultrawide_3d = false;
    bool ultrawide_ui = false;
};

float ReadGuestF32(uint32_t va, float fallback = 0.0f) {
    if (!safe_mem::CanAccess(va, 4u)) return fallback;
    float v = fallback;
    std::memcpy(&v, kernel::HostPtr(va), 4u);
    return v;
}

bool WriteGuestF32(uint32_t va, float v) {
    if (!safe_mem::CanAccess(va, 4u)) return false;
    std::memcpy(kernel::HostPtr(va), &v, 4u);
    return true;
}

AspectMetrics ComputeMetrics() {
    AspectMetrics m;
    m.guest_w = safe_mem::Read32(addr::kScreenWidth, 0u);
    m.guest_h = safe_mem::Read32(addr::kScreenHeight, 0u);
    if (m.guest_w == 0u || m.guest_h == 0u) return m;

    const float host_a = std::max(game::Aspect(), kAspect4x3);
    // MC3D chooses 720x480 with tune/ui/xboxws (16:9) vs 640x480 with tune/ui/xbox (4:3).
    const float ui_ref = (m.guest_w >= 720u) ? kAspect16x9 : kAspect4x3;
    const float hw_ratio = static_cast<float>(m.guest_h) / static_cast<float>(m.guest_w);

    m.host_aspect = host_a;
    m.ui_ref_aspect = ui_ref;
    m.host_par = hw_ratio * host_a;
    m.ref_par = hw_ratio * ui_ref;

    if (host_a > ui_ref + kAspectEps) {
        m.ultrawide_3d = true;
        // Keep full-width 20:9 / 21:9 UI & menus; only Radar and Speedometer apply local 1:1 ratio.
        m.ui_sx = ui_aspect_rules::AdjustScaleX(1.0f, false);
        m.ui_x_pad = static_cast<float>(m.guest_w) * (1.0f - m.ui_sx) * 0.5f;
        m.ultrawide_ui = m.ui_sx < 0.999f;
    }
    return m;
}

float WidgetAspectScaleX(const AspectMetrics& m) {
    if (!m.ultrawide_3d || m.host_aspect <= 0.01f) return 1.0f;
    return std::clamp(m.ui_ref_aspect / m.host_aspect, 0.5f, 1.0f);
}

int32_t MapXInt(int32_t x, const AspectMetrics& m) {
    return static_cast<int32_t>(std::lround(m.ui_x_pad + static_cast<float>(x) * m.ui_sx));
}

int32_t MapLocalXInt(int32_t x, float pivot_x, float sx) {
    return static_cast<int32_t>(std::lround(pivot_x + (static_cast<float>(x) - pivot_x) * sx));
}

int16_t ClampI16(int32_t v) {
    constexpr int32_t kMin = std::numeric_limits<int16_t>::min();
    constexpr int32_t kMax = std::numeric_limits<int16_t>::max();
    return static_cast<int16_t>(std::clamp(v, kMin, kMax));
}

// Updates the global 2D ortho viewport ([0x00558B90]) projection X scale/offset on aspect change.
void RefreshGlobalUiOrtho(const AspectMetrics& m) {
    const uint32_t vp = safe_mem::Read32(addr::kGlobalUiViewport, 0u);
    if (!vp || !safe_mem::CanAccess(vp, 0x170u)) return;
    const uint32_t flags = safe_mem::Read32(vp + 0x12Cu, 0u);
    if ((flags & 1u) == 0u) return;  // not ortho

    const uint32_t vx = safe_mem::Read32(vp + 0x160u, 1u);
    const uint32_t vy = safe_mem::Read32(vp + 0x164u, 1u);
    const uint32_t vw = safe_mem::Read32(vp + 0x168u, 0u);
    const uint32_t vh = safe_mem::Read32(vp + 0x16Cu, 0u);
    if (vx != 0u || vy != 0u || vw != m.guest_w || vh != m.guest_h) return;

    const float m00 = (2.0f * m.ui_sx) / static_cast<float>(m.guest_w);
    const float m30 = -m.ui_sx;
    WriteGuestF32(vp + 0x04u, m00);
    WriteGuestF32(vp + 0x34u, m30);
    kernel::W32(vp + 0x124u, safe_mem::Read32(vp + 0x124u, 0u) | 2u);
}

constexpr uint32_t kRaceSettingsPtrAddr = 0x0053F2E0u;
constexpr uint32_t kHudAnchorArrayOffset = 0x90u;
constexpr uint32_t kHudAnchorStride = 24u;
constexpr uint32_t kHudChildOffsets[] = {
    0x18u,  // hudMapLocal
    0x30u,  // hudZoneMeter
    0x60u,  // hudPowerup
};
constexpr uint32_t kHudSpeedoChildOffsets[] = {
    0x28u,  // hudSpeedometer
    0x2Cu,  // tachometer
    0x34u,  // hudGear
    0x3Cu,  // hudDamage
    0x40u,  // hudSSTurbo
    0x44u,  // hudNitro
};

int32_t EvalAnchorAxis(uint32_t axis_va, int32_t min_coord, int32_t max_coord) {
    if (!safe_mem::CanAccess(axis_va, 12u)) return min_coord;
    float rel_pos = ReadGuestF32(axis_va, 0.0f);
    if (!std::isfinite(rel_pos)) rel_pos = 0.0f;
    const int32_t min_dist = static_cast<int32_t>(safe_mem::Read32(axis_va + 4u, 0u));
    const int32_t max_dist = static_cast<int32_t>(safe_mem::Read32(axis_va + 8u, 0u));
    const int32_t span = max_coord - min_coord;
    const int32_t pos = static_cast<int32_t>(static_cast<float>(span) * rel_pos);
    const int32_t clamped = std::min(std::max(pos, min_dist), span - min_dist);
    if (rel_pos < 0.5f) {
        return min_coord + std::min(clamped, max_dist);
    }
    return min_coord + std::max(clamped, span - max_dist);
}

bool IsSinglePlayerHud(uint32_t hud_va, uint32_t& out_w, uint32_t& out_h) {
    if (!hud_va || !safe_mem::CanAccess(hud_va, 0x180u)) return false;
    out_w = safe_mem::Read32(addr::kScreenWidth, 0u);
    out_h = safe_mem::Read32(addr::kScreenHeight, 0u);
    if (out_w < 320u || out_w > 4096u || out_h < 240u || out_h > 4096u) return false;
    if (safe_mem::Read32(hud_va + 0x88u, 1u) != 0u) return false;

    const uint32_t race_settings = safe_mem::Read32(kRaceSettingsPtrAddr, 0u);
    if (!race_settings || !safe_mem::CanAccess(race_settings, 0x130u)) return false;
    if (safe_mem::Read32(race_settings + 0x50u, 2u) > 1u) return false;
    if (safe_mem::Read32(race_settings + 0x128u, 1u) != 0u) return false;
    return true;
}

bool IsTouchTopHudDesired() {
    return game::Opt().touch_controls && game::Opt().radar_on_top && input::TouchActive();
}

bool IsTouchSpeedoShiftDesired() {
    return IsTouchTopHudDesired();
}

int32_t TouchSpeedoShiftX(uint32_t guest_w) {
    return static_cast<int32_t>(std::lround(135.0f * (static_cast<float>(guest_w) / 720.0f)));
}

int32_t TopRadarAnchorY(uint32_t guest_h) {
    const float scale_y = static_cast<float>(guest_h) / 480.0f;
    // Place localMap cluster top-left (Y=72..200) cleanly below top touch buttons (Y=5..67)
    // and well above SteerStick. Speedometer (anchor 0) remains at its default bottom position.
    return static_cast<int32_t>(std::lround(65.0f * scale_y));
}

void ComputeRadarAnchorCoords(uint32_t hud_va, uint32_t guest_w, uint32_t guest_h,
                              bool touch_top, int32_t& out_x, int32_t& out_y) {
    const int32_t margin_x = static_cast<int32_t>(guest_w / 20u);
    const int32_t margin_y = static_cast<int32_t>(guest_h / 20u);
    const uint32_t anchor_base = hud_va + kHudAnchorArrayOffset + 1u * kHudAnchorStride;
    out_x = EvalAnchorAxis(anchor_base, margin_x, static_cast<int32_t>(guest_w) - margin_x);
    out_y = touch_top
                ? TopRadarAnchorY(guest_h)
                : EvalAnchorAxis(anchor_base + 12u, margin_y, static_cast<int32_t>(guest_h) - margin_y);
}

}  // namespace

bool IsMainBackbuffer() {
    const uint32_t dev = safe_mem::Read32(render_accuracy::addr::kD3dDevicePtr, 0u);
    if (!dev) return false;
    const uint32_t rt = safe_mem::Read32(dev + XDK_CDevice_RenderTarget, 0u);
    const uint32_t bb = safe_mem::Read32(dev + XDK_CDevice_BackBuffer, 0u);
    return rt != 0u && bb != 0u && rt == bb;
}

void SyncPixelAspect() {
    if (tl_ref_par_depth > 0) return;
    const AspectMetrics m = ComputeMetrics();
    if (m.guest_w == 0u || m.guest_h == 0u) return;

    const float cur = ReadGuestF32(addr::kPixelAspectRatio, 0.0f);
    if (std::fabs(cur - m.host_par) > 1e-4f) {
        WriteGuestF32(addr::kPixelAspectRatio, m.host_par);
    }
}

void OnSwap() {
    const AspectMetrics m = ComputeMetrics();
    if (m.guest_w == 0u || m.guest_h == 0u) return;

    SyncPixelAspect();

    const float prev = g_last_logged_aspect.load(std::memory_order_relaxed);
    if (std::fabs(prev - m.host_aspect) > 0.002f) {
        g_last_logged_aspect.store(m.host_aspect, std::memory_order_relaxed);
        RefreshGlobalUiOrtho(m);
        LOGR("[OK] aspect_fix: guest=%ux%u hostAspect=%.4f 3dPAR=%.4f uiRef=%.4f uiScaleX=%.4f uiPadX=%.1f fmv=native",
             m.guest_w, m.guest_h, m.host_aspect, m.host_par, m.ui_ref_aspect,
             m.ui_sx, m.ui_x_pad);
    }
}

void AdjustOrthoArgs(X86Context& ctx) {
    if (tl_ui_ortho_depth <= 0) return;
    const AspectMetrics m = ComputeMetrics();
    if (!m.ultrawide_ui) return;

    // sub_002D4D30(__thiscall ret 0x18): [esp+4]=left, [esp+8]=right, [esp+12]=bottom, [esp+16]=top
    const float left   = ReadGuestF32(ctx.esp + 0x04u, -1.0f);
    const float right  = ReadGuestF32(ctx.esp + 0x08u, -1.0f);
    const float bottom = ReadGuestF32(ctx.esp + 0x0Cu, -1.0f);
    const float top    = ReadGuestF32(ctx.esp + 0x10u, -1.0f);

    if (std::fabs(left) < 0.5f && std::fabs(top) < 0.5f &&
        std::fabs(right - static_cast<float>(m.guest_w)) < 0.5f &&
        std::fabs(bottom - static_cast<float>(m.guest_h)) < 0.5f) {
        const float pad_ortho = static_cast<float>(m.guest_w) * (1.0f - m.ui_sx) / (2.0f * m.ui_sx);
        WriteGuestF32(ctx.esp + 0x04u, -pad_ortho);
        WriteGuestF32(ctx.esp + 0x08u, static_cast<float>(m.guest_w) + pad_ortho);

        if (!g_logged_ui_ortho.exchange(true, std::memory_order_relaxed)) {
            LOGR("[OK] aspect_fix: 2D UI/Flash ortho pillarboxed to [%.1f .. %.1f] (sx=%.4f)",
                 -pad_ortho, static_cast<float>(m.guest_w) + pad_ortho, m.ui_sx);
        }
    }
}

void AdjustSetWindowArgs(X86Context& ctx) {
    SyncPixelAspect();
    if (tl_minimap_vp_depth <= 0) return;
    const AspectMetrics m = ComputeMetrics();
    const bool use_local = tl_local_aspect.active && tl_local_aspect.sx < 0.999f;
    if (!m.ultrawide_ui && !use_local) return;

    // sub_002D4F10(__thiscall ret 0x18): [esp+4]=x, [esp+8]=y, [esp+12]=w, [esp+16]=h
    if (!safe_mem::CanAccess(ctx.esp + 0x04u, 16u)) return;
    const int32_t orig_x = static_cast<int32_t>(kernel::R32(ctx.esp + 0x04u));
    const int32_t orig_w = static_cast<int32_t>(kernel::R32(ctx.esp + 0x0Cu));
    if (orig_w <= 0) return;

    const int32_t new_x0 = use_local
        ? MapLocalXInt(orig_x, tl_local_aspect.pivot_x, tl_local_aspect.sx)
        : MapXInt(orig_x, m);
    const int32_t new_x1 = use_local
        ? MapLocalXInt(orig_x + orig_w, tl_local_aspect.pivot_x, tl_local_aspect.sx)
        : MapXInt(orig_x + orig_w, m);
    const int32_t new_w  = std::max<int32_t>(1, new_x1 - new_x0);
    kernel::W32(ctx.esp + 0x04u, static_cast<uint32_t>(new_x0));
    kernel::W32(ctx.esp + 0x0Cu, static_cast<uint32_t>(new_w));
}

void AdjustHudIndicatorPos(uint32_t obj_va, uint32_t out_xy_va) {
    if (!out_xy_va || !safe_mem::CanAccess(out_xy_va, 8u)) return;
    constexpr float kRoamingSelectLeftShift = 44.0f;
    const float orig_x = ReadGuestF32(out_xy_va, 0.0f);
    const float orig_y = ReadGuestF32(out_xy_va + 4u, 0.0f);
    float new_x = orig_x - kRoamingSelectLeftShift;
    float new_y = orig_y;

    if (IsTouchTopHudDesired()) {
        const uint32_t guest_w = safe_mem::Read32(addr::kScreenWidth, 0u);
        const uint32_t guest_h = safe_mem::Read32(addr::kScreenHeight, 0u);
        const uint32_t race_settings = safe_mem::Read32(kRaceSettingsPtrAddr, 0u);
        const bool single_player = race_settings && safe_mem::CanAccess(race_settings, 0x54u) &&
                                   safe_mem::Read32(race_settings + 0x50u, 2u) <= 1u;
        if (single_player && guest_w >= 320u && guest_h >= 240u) {
            const float scale_y = static_cast<float>(guest_h) / 480.0f;
            if (orig_x > -30.0f && orig_y >= 40.0f * scale_y && orig_y <= 215.0f * scale_y) {
                new_x = std::max(orig_x, static_cast<float>(guest_w) * 0.27f);
                new_y = std::max(orig_y, 72.0f * scale_y);
                WriteGuestF32(out_xy_va + 4u, new_y);
            }
        }
    }
    WriteGuestF32(out_xy_va, new_x);

    static std::atomic<uint32_t> s_logged{0u};
    const uint32_t n = s_logged.fetch_add(1u, std::memory_order_relaxed);
    if (n < 3u) {
        const uint32_t state = obj_va ? safe_mem::Read32(obj_va + 0x54u, 0u) : 0u;
        LOGR("[OK] aspect_fix: hudIndicator(selectOn) state=%u pos=(%.1f,%.1f)->(%.1f,%.1f)",
             state, orig_x, orig_y, new_x, new_y);
    }
}

void AdjustHudAnchorPos(uint32_t hud_va, int32_t anchor_idx, uint32_t out_x_va, uint32_t out_y_va) {
    if (anchor_idx != 0 && anchor_idx != 1) return;
    uint32_t guest_w = 0u, guest_h = 0u;
    if (!IsSinglePlayerHud(hud_va, guest_w, guest_h)) return;
    if (!out_x_va || !out_y_va || !safe_mem::CanAccess(out_x_va, 4u) || !safe_mem::CanAccess(out_y_va, 4u)) {
        return;
    }
    if (anchor_idx == 1) {
        if (!IsTouchTopHudDesired()) return;
        kernel::W32(out_y_va, static_cast<uint32_t>(TopRadarAnchorY(guest_h)));
    } else if (IsTouchSpeedoShiftDesired()) {
        const int32_t orig_x = static_cast<int32_t>(kernel::R32(out_x_va));
        kernel::W32(out_x_va, static_cast<uint32_t>(orig_x - TouchSpeedoShiftX(guest_w)));
    }
}

void SyncHudTouchLayout(X86Context& ctx, uint8_t* base, uint32_t hud_va) {
    uint32_t guest_w = 0u, guest_h = 0u;
    if (!IsSinglePlayerHud(hud_va, guest_w, guest_h)) return;

    const AspectMetrics m = ComputeMetrics();
    const bool touch_top = IsTouchTopHudDesired();
    const bool shift_speedo = IsTouchSpeedoShiftDesired();
    static std::atomic<int> s_logged_mode{-1};
    const int mode_int = touch_top ? 1 : 0;
    const int prev_mode = s_logged_mode.exchange(mode_int, std::memory_order_relaxed);
    const bool mode_changed = (prev_mode != mode_int);
    if (mode_changed) {
        LOGR("[OK] aspect_fix: Modified HUD=%s (%ux%u uiScaleX=%.4f)",
             touch_top ? "ON" : "OFF", guest_w, guest_h, m.ui_sx);
    }

    int32_t radar_x = 0;
    int32_t radar_y = 0;
    ComputeRadarAnchorCoords(hud_va, guest_w, guest_h, touch_top, radar_x, radar_y);

    const int32_t margin_x = static_cast<int32_t>(guest_w / 20u);
    const uint32_t anchor0_base = hud_va + kHudAnchorArrayOffset;
    const int32_t speedo_anchor_x =
        EvalAnchorAxis(anchor0_base, margin_x, static_cast<int32_t>(guest_w) - margin_x) -
        (shift_speedo ? TouchSpeedoShiftX(guest_w) : 0);
    g_speedo_pivot_x.store(static_cast<float>(speedo_anchor_x), std::memory_order_relaxed);

    const float scale_y = static_cast<float>(guest_h) / 480.0f;
    const float scale_x = static_cast<float>(guest_w) / 640.0f;

    for (const uint32_t child_off : kHudChildOffsets) {
        const uint32_t w_va = safe_mem::Read32(hud_va + child_off, 0u);
        if (!w_va || !safe_mem::CanAccess(w_va, 0x28u)) continue;
        if (safe_mem::Read32(w_va + 0x18u, 0u) != hud_va) continue;
        const int32_t anchor_idx = static_cast<int32_t>(safe_mem::Read32(w_va + 0x1Cu, 0xFFFFFFFFu));
        if (anchor_idx != 1) continue;

        const int32_t pos_x = static_cast<int32_t>(safe_mem::Read32(w_va + 0x20u, 0u));
        const int32_t pos_y = static_cast<int32_t>(safe_mem::Read32(w_va + 0x24u, 0u));
        int32_t target_x = radar_x + pos_x;
        int32_t target_y = radar_y + pos_y;

        if (touch_top) {
            if (child_off == 0x30u) {
                // hudZoneMeter (43x221, orig PosY=-185): place beside top-left localMap without clipping.
                target_x = radar_x + static_cast<int32_t>(std::lround(42.0f * scale_x));
                target_y = radar_y + static_cast<int32_t>(std::lround(7.0f * scale_y));
            } else if (child_off == 0x60u) {
                // hudPowerup (45x45, orig PosY=-28): tuck right beneath top-left localMap.
                target_y = radar_y + static_cast<int32_t>(std::lround(139.0f * scale_y));
            }
        }

        if (child_off == 0x60u) {
            const int32_t cur_y = static_cast<int32_t>(safe_mem::Read32(w_va + 0x14u, 0u));
            const int32_t half_h = static_cast<int32_t>(guest_h / 2u);
            // Re-seed X whenever switching between top/bottom or mode changes so swap snaps immediately.
            const bool wrong_band = mode_changed ||
                                    (touch_top ? (cur_y > half_h || cur_y < radar_y) : (cur_y < half_h));
            if (wrong_band) {
                kernel::W32(w_va + 0x10u, static_cast<uint32_t>(target_x));
            }
            if (cur_y != target_y) {
                kernel::W32(w_va + 0x14u, static_cast<uint32_t>(target_y));
            }
            if (safe_mem::CanAccess(w_va, 0x5Cu)) {
                const int32_t act_pos_x = static_cast<int32_t>(safe_mem::Read32(w_va + 0x54u, 0u));
                const int32_t act_pos_y = static_cast<int32_t>(safe_mem::Read32(w_va + 0x58u, 0u));
                const int32_t target_act_x = radar_x + act_pos_x;
                const int32_t target_act_y = touch_top ? target_y : (radar_y + act_pos_y);
                kernel::W32(w_va + 0x4Cu, static_cast<uint32_t>(target_act_x));
                kernel::W32(w_va + 0x50u, static_cast<uint32_t>(target_act_y));
            }
        } else {
            const int32_t cur_x = static_cast<int32_t>(safe_mem::Read32(w_va + 0x10u, 0u));
            const int32_t cur_y = static_cast<int32_t>(safe_mem::Read32(w_va + 0x14u, 0u));
            const bool moved = (cur_x != target_x) || (cur_y != target_y);
            if (cur_x != target_x) kernel::W32(w_va + 0x10u, static_cast<uint32_t>(target_x));
            if (cur_y != target_y) kernel::W32(w_va + 0x14u, static_cast<uint32_t>(target_y));

            // hudMapLocal caches its D3D sub-viewport in [w_va + 0x48] during Init() via sub_000B9210.
            // Re-run sub_000B9210 live whenever the widget moves, mode toggles, or viewport rect/width drifts.
            if (child_off == 0x18u && base != nullptr && safe_mem::CanAccess(w_va + 0x40u, 0x0Cu)) {
                const uint32_t vp = safe_mem::Read32(w_va + 0x48u, 0u);
                const int32_t map_sz = static_cast<int32_t>(safe_mem::Read32(w_va + 0x40u, 0u));
                if (vp != 0u && map_sz > 0 && safe_mem::CanAccess(vp + 0x160u, 16u)) {
                    const int32_t vp_x = static_cast<int32_t>(safe_mem::Read32(vp + 0x160u, 0u));
                    const int32_t vp_y = static_cast<int32_t>(safe_mem::Read32(vp + 0x164u, 0u));
                    const int32_t vp_w = static_cast<int32_t>(safe_mem::Read32(vp + 0x168u, 0u));
                    const float wsx = WidgetAspectScaleX(m);
                    const int32_t want_vp_x = m.ultrawide_ui ? MapXInt(target_x, m) : target_x;
                    const int32_t want_vp_w = std::max<int32_t>(1, static_cast<int32_t>(std::lround(static_cast<float>(map_sz) * wsx)));
                    if (moved || mode_changed || vp_y != target_y ||
                        std::abs(vp_x - want_vp_x) > 1 || std::abs(vp_w - want_vp_w) > 1) {
                        X86Context saved = ctx;
                        ctx.ecx = w_va;
                        X86_PUSH32(0u);
                        sub_000B9210(ctx, base);
                        ctx = saved;
                    }
                }
            }
        }
    }

    for (const uint32_t child_off : kHudSpeedoChildOffsets) {
        const uint32_t w_va = safe_mem::Read32(hud_va + child_off, 0u);
        if (!w_va || !safe_mem::CanAccess(w_va, 0x28u)) continue;
        if (safe_mem::Read32(w_va + 0x18u, 0u) != hud_va) continue;
        const int32_t anchor_idx = static_cast<int32_t>(safe_mem::Read32(w_va + 0x1Cu, 0xFFFFFFFFu));
        if (anchor_idx != 0) continue;

        const int32_t pos_x = static_cast<int32_t>(safe_mem::Read32(w_va + 0x20u, 0u));
        const int32_t target_x = speedo_anchor_x + pos_x;
        const int32_t cur_x = static_cast<int32_t>(safe_mem::Read32(w_va + 0x10u, 0u));
        if (cur_x != target_x) kernel::W32(w_va + 0x10u, static_cast<uint32_t>(target_x));
    }
}

void HandleQuadBlit(X86Context& ctx, uint8_t* base, GuestFunc orig) {
    if (!IsMainBackbuffer() || !safe_mem::CanAccess(ctx.esp + 0x04u, 16u)) {
        orig(ctx, base);
        return;
    }

    const AspectMetrics m = ComputeMetrics();
    if (m.guest_w == 0u || m.guest_h == 0u) {
        orig(ctx, base);
        return;
    }

    const uint32_t arg_base = ctx.esp + 0x04u;
    const uint32_t saved_x0 = kernel::R32(arg_base + 0u);
    const uint32_t saved_y0 = kernel::R32(arg_base + 4u);
    const uint32_t saved_x1 = kernel::R32(arg_base + 8u);
    const uint32_t saved_y1 = kernel::R32(arg_base + 12u);

    const bool use_local = tl_local_aspect.active && tl_local_aspect.sx < 0.999f;
    if (tl_fs_bypass_depth <= 0 && (m.ultrawide_ui || use_local)) {
        const int32_t sx0 = static_cast<int32_t>(saved_x0);
        const int32_t sy0 = static_cast<int32_t>(saved_y0);
        const int32_t sx1 = static_cast<int32_t>(saved_x1);
        const int32_t sy1 = static_cast<int32_t>(saved_y1);

        // Preserve full-screen fades and menu backdrop covers edge-to-edge.
        if (!use_local && ui_aspect_rules::ShouldKeepFullScreenQuad(sx0, sy0, sx1, sy1, m.guest_w, m.guest_h)) {
            orig(ctx, base);
            return;
        }

        const int32_t nx0 = use_local
            ? MapLocalXInt(sx0, tl_local_aspect.pivot_x, tl_local_aspect.sx)
            : MapXInt(sx0, m);
        const int32_t nx1 = use_local
            ? MapLocalXInt(sx1, tl_local_aspect.pivot_x, tl_local_aspect.sx)
            : MapXInt(sx1, m);
        kernel::W32(arg_base + 0u, static_cast<uint32_t>(nx0));
        kernel::W32(arg_base + 8u, static_cast<uint32_t>(nx1));

        orig(ctx, base);

        kernel::W32(arg_base + 0u, saved_x0);
        kernel::W32(arg_base + 8u, saved_x1);
        return;
    }

    orig(ctx, base);
}

void HandleFontBlit(X86Context& ctx, uint8_t* base, GuestFunc orig) {
    const AspectMetrics m = ComputeMetrics();
    const bool use_local = tl_local_aspect.active && tl_local_aspect.sx < 0.999f;
    if ((!m.ultrawide_ui && !use_local) || !IsMainBackbuffer() || !safe_mem::CanAccess(ctx.esp + 0x04u, 16u)) {
        orig(ctx, base);
        return;
    }

    // sub_002D1F00(float* pos, int16_t* quads, uint8_t* uvs, uint32_t count, uint32_t color, uint8_t flag)
    const uint32_t pos_va   = kernel::R32(ctx.esp + 0x04u);
    const uint32_t quads_va = kernel::R32(ctx.esp + 0x08u);
    const uint32_t count    = kernel::R32(ctx.esp + 0x10u);
    if (count == 0u || count > 4096u ||
        !safe_mem::CanAccess(pos_va, 12u) ||
        !safe_mem::CanAccess(quads_va, count * 8u)) {
        orig(ctx, base);
        return;
    }

    const float sx = use_local ? tl_local_aspect.sx : m.ui_sx;
    const float orig_pos_x = ReadGuestF32(pos_va, 0.0f);
    const float new_pos_x = use_local
        ? (tl_local_aspect.pivot_x + (orig_pos_x - tl_local_aspect.pivot_x) * sx)
        : (m.ui_x_pad + orig_pos_x * sx);
    WriteGuestF32(pos_va, new_pos_x);

    int16_t* guest_quads = reinterpret_cast<int16_t*>(kernel::HostPtr(quads_va));
    constexpr uint32_t kStackGlyphs = 256u;
    int16_t stack_saved[kStackGlyphs * 4u];
    std::vector<int16_t> heap_saved;
    int16_t* saved = stack_saved;
    if (count > kStackGlyphs) {
        heap_saved.resize(static_cast<size_t>(count) * 4u);
        saved = heap_saved.data();
    }
    std::memcpy(saved, guest_quads, static_cast<size_t>(count) * 8u);

    for (uint32_t i = 0; i < count; ++i) {
        const int32_t dx = saved[i * 4u + 0u];
        const int32_t dw = saved[i * 4u + 2u];
        const int32_t nx0 = static_cast<int32_t>(std::lround(static_cast<float>(dx) * sx));
        const int32_t nx1 = static_cast<int32_t>(std::lround(static_cast<float>(dx + dw) * sx));
        guest_quads[i * 4u + 0u] = ClampI16(nx0);
        guest_quads[i * 4u + 2u] = ClampI16(nx1 - nx0);
    }

    orig(ctx, base);

    std::memcpy(guest_quads, saved, static_cast<size_t>(count) * 8u);
    WriteGuestF32(pos_va, orig_pos_x);
}

bool MapClearRectsIfMinimap(uint32_t count, const uint8_t* rects, uint32_t* out_rects, uint32_t max_rects) {
    if (tl_minimap_clear_depth <= 0 || !rects || !out_rects || count == 0u || count > max_rects) return false;
    if (!IsMainBackbuffer()) return false;
    const AspectMetrics m = ComputeMetrics();
    const bool use_local = tl_local_aspect.active && tl_local_aspect.sx < 0.999f;
    if ((!m.ultrawide_ui && !use_local) || m.guest_w == 0u) return false;

    for (uint32_t i = 0u; i < count; ++i) {
        int32_t r[4];
        std::memcpy(r, rects + static_cast<size_t>(i) * sizeof(r), sizeof(r));
        const int32_t ml = use_local
            ? MapLocalXInt(r[0], tl_local_aspect.pivot_x, tl_local_aspect.sx)
            : MapXInt(r[0], m);
        const int32_t mr = use_local
            ? MapLocalXInt(r[2], tl_local_aspect.pivot_x, tl_local_aspect.sx)
            : MapXInt(r[2], m);
        const int32_t l = std::max<int32_t>(0, ml - 1);
        const int32_t ri = std::min<int32_t>(static_cast<int32_t>(m.guest_w), mr + 1);
        r[0] = l;
        r[2] = std::max<int32_t>(l, ri);
        std::memcpy(out_rects + static_cast<size_t>(i) * 4u, r, sizeof(r));
    }
    return true;
}

void AdjustMinimapImmediateQuad() {
    if (tl_minimap_clear_depth <= 0 || !tl_local_aspect.active || tl_local_aspect.sx >= 0.999f) return;
    if (!IsMainBackbuffer()) return;

    // Only adjust immediate quads drawn after sub_002D6CC0(1) switched to the global 2D UI viewport.
    // Draws inside hudMapLocal's own sub-viewport ([esi + 0x48]) are already narrowed to 1:1.
    const uint32_t cur_vp = safe_mem::Read32(0x00558BB4u, 0u);
    const uint32_t ui_vp = safe_mem::Read32(addr::kGlobalUiViewport, 0u);
    if (cur_vp == 0u || cur_vp != ui_vp) return;

    const uint32_t fvf = safe_mem::Read32(0x00559A90u, 0u);
    uint32_t stride = 0u;
    uint32_t end_va = 0u;
    if (fvf == 0x142u) {
        stride = 24u;
        end_va = safe_mem::Read32(0x00559A6Cu, 0u);
    } else if (fvf == 0x152u) {
        stride = 36u;
        end_va = safe_mem::Read32(0x00559A98u, 0u);
    } else {
        return;
    }

    const uint32_t hdr_va = safe_mem::Read32(0x00559A7Cu, 0u);
    if (hdr_va == 0u || end_va <= hdr_va + 4u) return;
    const uint32_t bytes = end_va - (hdr_va + 4u);
    if ((bytes % stride) != 0u) return;
    const uint32_t count = bytes / stride;
    if (count == 0u || count > 64u) return;

    const uint32_t start = hdr_va + 4u;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t va = start + i * stride;
        if (!safe_mem::CanAccess(va, 4u)) break;
        const float orig_x = ReadGuestF32(va, 0.0f);
        const float new_x = tl_local_aspect.pivot_x + (orig_x - tl_local_aspect.pivot_x) * tl_local_aspect.sx;
        WriteGuestF32(va, new_x);
    }
}

// ============================================================================
// RAII Scope Guards
// ============================================================================

ScopedFullScreenBypass::ScopedFullScreenBypass() { ++tl_fs_bypass_depth; }
ScopedFullScreenBypass::~ScopedFullScreenBypass() { --tl_fs_bypass_depth; }

ScopedUiOrtho::ScopedUiOrtho() { ++tl_ui_ortho_depth; }
ScopedUiOrtho::~ScopedUiOrtho() { --tl_ui_ortho_depth; }

ScopedMinimapSubViewport::ScopedMinimapSubViewport(uint32_t radar_widget_va) {
    ++tl_minimap_vp_depth;
    prev_active_ = tl_local_aspect.active;
    prev_pivot_x_ = tl_local_aspect.pivot_x;
    prev_sx_ = tl_local_aspect.sx;
    if (radar_widget_va != 0u && safe_mem::CanAccess(radar_widget_va + 0x10u, 8u)) {
        const AspectMetrics m = ComputeMetrics();
        const float sx = WidgetAspectScaleX(m);
        if (sx < 0.999f) {
            tl_local_aspect.active = true;
            tl_local_aspect.pivot_x = static_cast<float>(static_cast<int32_t>(safe_mem::Read32(radar_widget_va + 0x10u, 0u)));
            tl_local_aspect.sx = sx;
        }
    }
}
ScopedMinimapSubViewport::~ScopedMinimapSubViewport() {
    tl_local_aspect.active = prev_active_;
    tl_local_aspect.pivot_x = prev_pivot_x_;
    tl_local_aspect.sx = prev_sx_;
    --tl_minimap_vp_depth;
}

ScopedMinimapClear::ScopedMinimapClear(uint32_t radar_widget_va) {
    ++tl_minimap_clear_depth;
    prev_active_ = tl_local_aspect.active;
    prev_pivot_x_ = tl_local_aspect.pivot_x;
    prev_sx_ = tl_local_aspect.sx;
    if (radar_widget_va != 0u && safe_mem::CanAccess(radar_widget_va + 0x10u, 8u)) {
        const AspectMetrics m = ComputeMetrics();
        const float sx = WidgetAspectScaleX(m);
        if (sx < 0.999f) {
            tl_local_aspect.active = true;
            tl_local_aspect.pivot_x = static_cast<float>(static_cast<int32_t>(safe_mem::Read32(radar_widget_va + 0x10u, 0u)));
            tl_local_aspect.sx = sx;
        }
    }
}
ScopedMinimapClear::~ScopedMinimapClear() {
    tl_local_aspect.active = prev_active_;
    tl_local_aspect.pivot_x = prev_pivot_x_;
    tl_local_aspect.sx = prev_sx_;
    --tl_minimap_clear_depth;
}

ScopedSpeedoAspect::ScopedSpeedoAspect(X86Context& ctx, uint8_t* base, uint32_t widget_va, bool has_ortho_vp)
    : ctx_(&ctx), base_(base) {
    prev_active_ = tl_local_aspect.active;
    prev_pivot_x_ = tl_local_aspect.pivot_x;
    prev_sx_ = tl_local_aspect.sx;

    const AspectMetrics m = ComputeMetrics();
    const float sx = WidgetAspectScaleX(m);
    if (sx >= 0.999f || m.guest_w == 0u || !widget_va || !safe_mem::CanAccess(widget_va + 0x10u, 0x28u)) {
        return;
    }

    float pivot_x = g_speedo_pivot_x.load(std::memory_order_relaxed);
    if (pivot_x <= 0.0f) {
        pivot_x = static_cast<float>(static_cast<int32_t>(safe_mem::Read32(widget_va + 0x10u, 0u)));
    }
    tl_local_aspect.active = true;
    tl_local_aspect.pivot_x = pivot_x;
    tl_local_aspect.sx = sx;

    if (has_ortho_vp) {
        const uint32_t vp = safe_mem::Read32(widget_va + 0x34u, 0u);
        if (vp != 0u && safe_mem::CanAccess(vp, 0x170u) && (safe_mem::Read32(vp + 0x12Cu, 0u) & 1u) != 0u) {
            const uint32_t vw = safe_mem::Read32(vp + 0x168u, 0u);
            if (vw == m.guest_w) {
                saved_m00_ = ReadGuestF32(vp + 0x04u, 0.0f);
                saved_m30_ = ReadGuestF32(vp + 0x34u, 0.0f);
                const float gw = static_cast<float>(m.guest_w);
                const float new_m00 = (2.0f * sx) / gw;
                const float new_m30 = (2.0f * pivot_x * (1.0f - sx)) / gw - 1.0f;
                WriteGuestF32(vp + 0x04u, new_m00);
                WriteGuestF32(vp + 0x34u, new_m30);
                kernel::W32(vp + 0x124u, safe_mem::Read32(vp + 0x124u, 0u) | 2u);
                patched_vp_ = vp;
            }
        }
    }
}

ScopedSpeedoAspect::~ScopedSpeedoAspect() {
    if (patched_vp_ != 0u) {
        WriteGuestF32(patched_vp_ + 0x04u, saved_m00_);
        WriteGuestF32(patched_vp_ + 0x34u, saved_m30_);
        kernel::W32(patched_vp_ + 0x124u, safe_mem::Read32(patched_vp_ + 0x124u, 0u) | 2u);
        if (ctx_ != nullptr && base_ != nullptr && safe_mem::Read32(0x00558BB4u, 0u) == patched_vp_) {
            X86Context& ctx = *ctx_;
            uint8_t* base = base_;
            X86Context saved = ctx;
            ctx.ecx = patched_vp_;
            X86_PUSH32(0u);
            sub_002D4520(ctx, base);
            ctx = saved;
        }
    }
    tl_local_aspect.active = prev_active_;
    tl_local_aspect.pivot_x = prev_pivot_x_;
    tl_local_aspect.sx = prev_sx_;
}

ScopedCityMapDraw::ScopedCityMapDraw() { ++tl_city_map_draw_depth; }
ScopedCityMapDraw::~ScopedCityMapDraw() { --tl_city_map_draw_depth; }

bool ShouldSkipWorldForCityMap() {
    return game::Telemetry().in_city_map.load(std::memory_order_relaxed) && tl_city_map_draw_depth <= 0;
}

bool IsUiOrtho() {
    return tl_ui_ortho_depth > 0;
}

ScopedRefPixelAspect::ScopedRefPixelAspect() {
    ++tl_ref_par_depth;
    const AspectMetrics m = ComputeMetrics();
    if (m.ultrawide_3d) {
        saved_par_ = ReadGuestF32(addr::kPixelAspectRatio, m.host_par);
        WriteGuestF32(addr::kPixelAspectRatio, m.ref_par);
        active_ = true;
    }
}

ScopedRefPixelAspect::~ScopedRefPixelAspect() {
    if (active_) {
        WriteGuestF32(addr::kPixelAspectRatio, saved_par_);
    }
    --tl_ref_par_depth;
}

}  // namespace aspect_fix
}  // namespace game
