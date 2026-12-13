// Crash guards for stale/corrupted vehicle decal textures and unsafe swizzle buffers.
// Targets 0x000F2B5D in sub_000F2900 (e.g. Race 3 "No Way Out" vs Caesar).

#include <atomic>
#include <cstdint>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "game/guest_mem_safe.h"

namespace {

constexpr uint32_t kGuestTextStart = 0x00010000u;
constexpr uint32_t kGuestTextEnd = 0x00440000u;
constexpr uint32_t kGuestRdataStart = 0x00440000u;
constexpr uint32_t kGuestRdataEnd = 0x004D0000u;

std::atomic<uint32_t> g_decal_guard_logs{0};
std::atomic<uint32_t> g_swizzle_guard_logs{0};

bool IsInGuestRange(uint32_t va, uint32_t lo, uint32_t hi) {
    return va >= lo && va < hi;
}

bool IsValidD3DTexture(uint32_t tex_va) {
    if (!tex_va || !game::safe_mem::CanAccess(tex_va, 0x20u)) return false;
    const uint32_t vtbl = game::safe_mem::Read32(tex_va, 0u);
    if (!IsInGuestRange(vtbl, kGuestRdataStart, kGuestRdataEnd)) return false;
    if (!game::safe_mem::CanAccess(vtbl, 0x60u)) return false;
    // sub_000F2900 calls +0x28 (Width), +0x2C (Height), +0x58 (LockRect), +0x5C (UnlockRect).
    const uint32_t fn28 = game::safe_mem::Read32(vtbl + 0x28u, 0u);
    const uint32_t fn2c = game::safe_mem::Read32(vtbl + 0x2Cu, 0u);
    const uint32_t fn58 = game::safe_mem::Read32(vtbl + 0x58u, 0u);
    const uint32_t fn5c = game::safe_mem::Read32(vtbl + 0x5Cu, 0u);
    return IsInGuestRange(fn28, kGuestTextStart, kGuestTextEnd) &&
           IsInGuestRange(fn2c, kGuestTextStart, kGuestTextEnd) &&
           IsInGuestRange(fn58, kGuestTextStart, kGuestTextEnd) &&
           IsInGuestRange(fn5c, kGuestTextStart, kGuestTextEnd);
}

}  // namespace

// sub_000F2900() - __thiscall (ecx = mcCarVisual/decal owner), ret 0
extern "C" void __imp__sub_000F2900(X86Context& ctx, uint8_t* base);
extern "C" void sub_000F2900(X86Context& ctx, uint8_t* base) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx, 0x1830u)) {
        if (++g_decal_guard_logs <= 24u) {
            LOGR("[DANGER] crash_guard: skipped sub_000F2900 invalid this=%08X", ctx.ecx);
        }
        ctx.eax = 0u;
        ctx.esp += 4u;
        return;
    }

    const uint32_t decal_tex = game::safe_mem::Read32(ctx.ecx + 0x1804u, 0u);
    const uint8_t flag_121f = game::safe_mem::Read8(ctx.ecx + 0x121Fu, 0u);
    const uint8_t flag_1220 = game::safe_mem::Read8(ctx.ecx + 0x1220u, 0u);
    const bool needs_bake = (flag_121f == 0u && flag_1220 == 0u);

    if ((decal_tex != 0u && !IsValidD3DTexture(decal_tex)) ||
        (needs_bake && !IsValidD3DTexture(decal_tex))) {
        const uint32_t vtbl = (decal_tex && game::safe_mem::CanAccess(decal_tex, 4u))
                                  ? game::safe_mem::Read32(decal_tex, 0u)
                                  : 0u;
        if (++g_decal_guard_logs <= 24u) {
            LOGR("[DANGER] crash_guard: skipped sub_000F2900 corrupted decal_tex=%08X (vtbl=%08X, this=%08X)",
                 decal_tex, vtbl, ctx.ecx);
        }
        ctx.eax = 0u;
        ctx.esp += 4u;
        return;
    }

    __imp__sub_000F2900(ctx, base);
}

// sub_000F5E10() - __thiscall (ecx = mcCarVisual), ret 0, returns al
extern "C" void __imp__sub_000F5E10(X86Context& ctx, uint8_t* base);
extern "C" void sub_000F5E10(X86Context& ctx, uint8_t* base) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx, 0x3124u)) {
        if (++g_decal_guard_logs <= 24u) {
            LOGR("[DANGER] crash_guard: skipped sub_000F5E10 invalid this=%08X", ctx.ecx);
        }
        ctx.eax = 0u;
        ctx.esp += 4u;
        return;
    }

    const uint32_t decal_tex = game::safe_mem::Read32(ctx.ecx + 0x1804u, 0u);
    if (decal_tex != 0u && !IsValidD3DTexture(decal_tex)) {
        const uint32_t vtbl = game::safe_mem::CanAccess(decal_tex, 4u)
                                  ? game::safe_mem::Read32(decal_tex, 0u)
                                  : 0u;
        if (++g_decal_guard_logs <= 24u) {
            LOGR("[DANGER] crash_guard: skipped sub_000F5E10 corrupted decal_tex=%08X (vtbl=%08X, this=%08X)",
                 decal_tex, vtbl, ctx.ecx);
        }
        ctx.eax = 0u;
        ctx.esp += 4u;
        return;
    }

    __imp__sub_000F5E10(ctx, base);
}

// sub_003821A5 (XGSwizzleRect) - __stdcall ret 0x20 (8 args)
extern "C" void __imp__sub_003821A5(X86Context& ctx, uint8_t* base);
extern "C" void sub_003821A5(X86Context& ctx, uint8_t* base) {
    if (!game::safe_mem::CanAccess(ctx.esp + 4u, 32u)) {
        ctx.esp += 36u;
        return;
    }
    const uint32_t p_src = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t p_dest = game::safe_mem::Read32(ctx.esp + 16u, 0u);
    const uint32_t width = game::safe_mem::Read32(ctx.esp + 20u, 0u);
    const uint32_t height = game::safe_mem::Read32(ctx.esp + 24u, 0u);
    if (!p_src || !p_dest ||
        !game::safe_mem::CanAccess(p_src, 4u) ||
        !game::safe_mem::CanAccess(p_dest, 4u) ||
        width == 0u || height == 0u || width > 4096u || height > 4096u) {
        if (++g_swizzle_guard_logs <= 24u) {
            LOGR("[DANGER] crash_guard: skipped unsafe XGSwizzleRect(src=%08X dst=%08X w=%u h=%u)",
                 p_src, p_dest, width, height);
        }
        ctx.esp += 36u;
        return;
    }

    __imp__sub_003821A5(ctx, base);
}
