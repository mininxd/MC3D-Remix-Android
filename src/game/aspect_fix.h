#pragma once
#include <cstdint>

struct X86Context;

namespace game {
namespace aspect_fix {

// Guest display mode & viewport globals (XDK 5849, default.xbe).
namespace addr {
constexpr uint32_t kScreenWidth        = 0x004B4D60u;
constexpr uint32_t kScreenHeight       = 0x004B4D64u;
constexpr uint32_t kPixelAspectRatio   = 0x004B4E88u;
constexpr uint32_t kGlobalUiViewport   = 0x00558B90u;
}  // namespace addr

using GuestFunc = void (*)(X86Context&, uint8_t*);

// Keeps MC3D's pixel aspect ratio ([0x004B4E88]) synced to true host Aspect() for HOR+ 3D.
void SyncPixelAspect();

// Per-frame swap hook: handles dynamic display aspect changes and logs status once.
void OnSwap();

// Returns true iff the active D3D8 render target is the main backbuffer (not an offscreen RT).
bool IsMainBackbuffer();

// Hook helpers invoked by aspect_hooks.cpp, render_draw_hooks.cpp, and d3d8.cpp.
void AdjustOrthoArgs(X86Context& ctx);
void AdjustSetWindowArgs(X86Context& ctx);
void AdjustHudIndicatorPos(uint32_t obj_va, uint32_t out_xy_va);
void AdjustHudAnchorPos(uint32_t hud_va, int32_t anchor_idx, uint32_t out_x_va, uint32_t out_y_va);
void SyncHudTouchLayout(X86Context& ctx, uint8_t* base, uint32_t hud_va);
void HandleQuadBlit(X86Context& ctx, uint8_t* base, GuestFunc orig);
void HandleFontBlit(X86Context& ctx, uint8_t* base, GuestFunc orig);
// Maps D3DRECT left/right X coords when inside ScopedMinimapClear on the main backbuffer.
// Returns true and writes mapped int32_t[4]*count rects into out_rects if remapping applied.
bool MapClearRectsIfMinimap(uint32_t count, const uint8_t* rects, uint32_t* out_rects, uint32_t max_rects);
// Remaps immediate-mode 2D quad X coords in sub_002D5E40 when hudMapLocal temporarily binds
// the global fullscreen UI viewport (prevents right-edge vertical rectangle reflection bleed).
void AdjustMinimapImmediateQuad();

// RAII thread-local scope guards for classifying draw & viewport contexts.
class ScopedFullScreenBypass {
public:
    ScopedFullScreenBypass();
    ~ScopedFullScreenBypass();
    ScopedFullScreenBypass(const ScopedFullScreenBypass&) = delete;
    ScopedFullScreenBypass& operator=(const ScopedFullScreenBypass&) = delete;
};

class ScopedUiOrtho {
public:
    ScopedUiOrtho();
    ~ScopedUiOrtho();
    ScopedUiOrtho(const ScopedUiOrtho&) = delete;
    ScopedUiOrtho& operator=(const ScopedUiOrtho&) = delete;
};

class ScopedMinimapSubViewport {
public:
    explicit ScopedMinimapSubViewport(uint32_t radar_widget_va = 0u);
    ~ScopedMinimapSubViewport();
    ScopedMinimapSubViewport(const ScopedMinimapSubViewport&) = delete;
    ScopedMinimapSubViewport& operator=(const ScopedMinimapSubViewport&) = delete;
private:
    bool prev_active_ = false;
    float prev_pivot_x_ = 0.0f;
    float prev_sx_ = 1.0f;
};

class ScopedMinimapClear {
public:
    explicit ScopedMinimapClear(uint32_t radar_widget_va = 0u);
    ~ScopedMinimapClear();
    ScopedMinimapClear(const ScopedMinimapClear&) = delete;
    ScopedMinimapClear& operator=(const ScopedMinimapClear&) = delete;
private:
    bool prev_active_ = false;
    float prev_pivot_x_ = 0.0f;
    float prev_sx_ = 1.0f;
};

class ScopedSpeedoAspect {
public:
    ScopedSpeedoAspect(X86Context& ctx, uint8_t* base, uint32_t widget_va, bool has_ortho_vp);
    ~ScopedSpeedoAspect();
    ScopedSpeedoAspect(const ScopedSpeedoAspect&) = delete;
    ScopedSpeedoAspect& operator=(const ScopedSpeedoAspect&) = delete;
private:
    X86Context* ctx_ = nullptr;
    uint8_t* base_ = nullptr;
    bool prev_active_ = false;
    float prev_pivot_x_ = 0.0f;
    float prev_sx_ = 1.0f;
    uint32_t patched_vp_ = 0u;
    float saved_m00_ = 0.0f;
    float saved_m30_ = 0.0f;
};

class ScopedCityMapDraw {
public:
    ScopedCityMapDraw() { ++depth_; }
    ~ScopedCityMapDraw() { --depth_; }
    static bool Active() { return depth_ != 0; }
    ScopedCityMapDraw(const ScopedCityMapDraw&) = delete;
    ScopedCityMapDraw& operator=(const ScopedCityMapDraw&) = delete;
private:
    static inline thread_local unsigned depth_ = 0;
};

// True when Fullscreen City Map is active and current call is NOT inside map drawing.
bool ShouldSkipWorldForCityMap();
// True when executing inside ScopedUiOrtho (2D/ortho Flash & HUD transforms).
bool IsUiOrtho();

class ScopedRefPixelAspect {
public:
    ScopedRefPixelAspect();
    ~ScopedRefPixelAspect();
    ScopedRefPixelAspect(const ScopedRefPixelAspect&) = delete;
    ScopedRefPixelAspect& operator=(const ScopedRefPixelAspect&) = delete;
private:
    float saved_par_ = 0.0f;
    bool active_ = false;
};

}  // namespace aspect_fix
}  // namespace game
