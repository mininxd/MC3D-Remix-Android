#include "game/d3d_guest_sync.h"

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>

#include "common/options.h"
#include "d3d/gpu_frame.h"
#include "game/deferred_tss_guard.h"
#include "game/guest_mem_safe.h"
#include "game/object_logger.h"
#include "game/render_accuracy_internal.h"
#include "kernel/kernel.h"

namespace game {
namespace d3d_sync {

namespace {

constexpr uint32_t kDummySimpleMethod = 0x1D90u;

std::array<uint32_t, gpu::kRsDeferredFirst> g_simple_method_lut{};
std::atomic<bool> g_simple_lut_ready{false};
std::mutex g_simple_lut_mu;

void InitSimpleMethodLut() {
    std::lock_guard<std::mutex> lock(g_simple_lut_mu);
    if (g_simple_lut_ready.load(std::memory_order_relaxed)) return;
    if (!safe_mem::CanAccess(kD3dSimpleEncodeTable, gpu::kRsDeferredFirst * 4u)) return;
    const auto* tbl = static_cast<const uint32_t*>(kernel::HostPtr(kD3dSimpleEncodeTable));
    for (uint32_t rs = 0; rs < gpu::kRsDeferredFirst; ++rs) {
        const uint32_t method = tbl[rs] & 0x1FFCu;
        g_simple_method_lut[rs] = (method == kDummySimpleMethod) ? 0u : method;
    }
    g_simple_lut_ready.store(true, std::memory_order_release);
}

}  // namespace

uint32_t SimpleMethodForRs(uint32_t rs) {
    if (rs >= gpu::kRsDeferredFirst) return 0u;
    if (!g_simple_lut_ready.load(std::memory_order_acquire)) {
        InitSimpleMethodLut();
        if (!g_simple_lut_ready.load(std::memory_order_acquire)) {
            const uint32_t enc = safe_mem::Read32(kD3dSimpleEncodeTable + rs * 4u, 0u);
            const uint32_t method = enc & 0x1FFCu;
            return (method == kDummySimpleMethod) ? 0u : method;
        }
    }
    const uint32_t cached = g_simple_method_lut[rs];
    if (game::Opt().debug_logging) {
        const uint32_t enc = safe_mem::Read32(kD3dSimpleEncodeTable + rs * 4u, 0u);
        const uint32_t raw = enc & 0x1FFCu;
        const uint32_t expected = (raw == kDummySimpleMethod) ? 0u : raw;
        if (cached != expected) {
            game::objlog::LogRenderAudit(true, "LUT_ERR", rs, "rs=%u lut=0x%X mem=0x%X",
                                         rs, cached, expected);
            return expected;
        }
    }
    return cached;
}

uint32_t D3d8TransformType(uint32_t xdk_type) {
    if (xdk_type < 2u) return xdk_type + 2u;
    if (xdk_type < 6u) return xdk_type + 14u;
    return xdk_type + 250u;
}

void PullGuestDeferredToHost(gpu::State& s) {
    bool changed = false;
    if (safe_mem::CanAccess(render_accuracy::addr::kD3dDeferredTss, 4u * 0x80u)) {
        const auto* tss_base =
            static_cast<const uint32_t*>(kernel::HostPtr(render_accuracy::addr::kD3dDeferredTss));
        for (uint32_t st = 0; st < 4u; ++st) {
            const uint32_t* row = tss_base + st * 32u;
            if (std::memcmp(s.tss[st].data(), row, 22u * sizeof(uint32_t)) != 0) {
                std::memcpy(s.tss[st].data(), row, 22u * sizeof(uint32_t));
                changed = true;
            }
            if (s.tss[st][gpu::kTssTexCoordIndex] != row[gpu::kTssTexCoordIndex]) {
                s.tss[st][gpu::kTssTexCoordIndex] = row[gpu::kTssTexCoordIndex];
                changed = true;
            }
        }
    }
    constexpr uint32_t kRsCount = gpu::kRsComplexFirst - gpu::kRsDeferredFirst;
    const uint32_t rs_va = render_accuracy::addr::kD3dRenderState + gpu::kRsDeferredFirst * 4u;
    if (safe_mem::CanAccess(rs_va, kRsCount * 4u)) {
        const auto* rs_base = static_cast<const uint32_t*>(kernel::HostPtr(rs_va));
        if (std::memcmp(&s.rs[gpu::kRsDeferredFirst], rs_base, kRsCount * sizeof(uint32_t)) != 0) {
            std::memcpy(&s.rs[gpu::kRsDeferredFirst], rs_base, kRsCount * sizeof(uint32_t));
            changed = true;
        }
    }
    if (changed) gpu::MarkStateDirty(gpu::kDirtyRsTss);
}

void MirrorHostStateToGuest(const gpu::State& s) {
    const uint32_t pDev = safe_mem::Read32(render_accuracy::addr::kD3dDevicePtr, 0u);
    if (pDev && safe_mem::CanAccess(pDev + kDevVertexShaderHnd, 4u)) {
        const uint32_t ps_h = s.ps ? s.ps->handle : 0u;
        if (kernel::R32(pDev + render_accuracy::addr::kDevPixelShader) != ps_h) {
            kernel::W32(pDev + render_accuracy::addr::kDevPixelShader, ps_h);
        }
        if (kernel::R32(pDev + kDevVertexShaderHnd) != s.vs_handle) {
            kernel::W32(pDev + kDevVertexShaderHnd, s.vs_handle);
        }
        const uint32_t vs_ptr =
            ((s.vs_handle & 1u) && (s.vs_handle & ~1u)) ? (s.vs_handle & ~1u) : kD3dFvfShaderStruct;
        if (kernel::R32(pDev + kDevVertexShaderPtr) != vs_ptr) {
            kernel::W32(pDev + kDevVertexShaderPtr, vs_ptr);
        }
    }

    if (!safe_mem::CanAccess(render_accuracy::addr::kD3dRenderState, gpu::kRsDeferredFirst * 4u)) {
        return;
    }
    const uint32_t start_rs = s.ps ? 0u : 57u;
    auto* guest_rs = static_cast<uint32_t*>(kernel::HostPtr(render_accuracy::addr::kD3dRenderState));
    for (uint32_t rs = start_rs; rs < gpu::kRsDeferredFirst; ++rs) {
        const uint32_t method = SimpleMethodForRs(rs);
        if (!method) continue;
        const uint32_t idx = method >> 2;
        if (idx < s.simple.size() && guest_rs[rs] != s.simple[idx]) {
            guest_rs[rs] = s.simple[idx];
        }
    }
}

uint32_t ReadRenderState(const gpu::State& s, uint32_t rs) {
    if (rs < gpu::kRsDeferredFirst) {
        const uint32_t method = SimpleMethodForRs(rs);
        if (method && (method >> 2) < s.simple.size()) return s.simple[method >> 2];
        return safe_mem::Read32(render_accuracy::addr::kD3dRenderState + rs * 4u, 0u);
    }
    if (rs < gpu::kRsMax) return s.rs[rs];
    return 0u;
}

void ApplyRenderState(gpu::State& s, uint32_t rs, uint32_t val) {
    if (rs >= gpu::kRsMax) return;
    if (rs < gpu::kRsDeferredFirst) {
        const uint32_t method = SimpleMethodForRs(rs);
        if (method && (method >> 2) < s.simple.size() && s.simple[method >> 2] != val) {
            s.simple[method >> 2] = val;
            gpu::MarkStateDirty(gpu::kDirtySimple);
        }
    } else if (s.rs[rs] != val) {
        s.rs[rs] = val;
        gpu::MarkStateDirty(gpu::kDirtyRsTss);
    }
    const uint32_t ea = render_accuracy::addr::kD3dRenderState + rs * 4u;
    if (safe_mem::CanAccess(ea, 4u) && kernel::R32(ea) != val) {
        render_accuracy::ScopedGuestTssGuard::NotifyWriteRs(rs);
        kernel::W32(ea, val);
    }
}

void ApplyTextureStageState(gpu::State& s, uint32_t stage, uint32_t slot, uint32_t val) {
    if (stage >= 4u || slot >= gpu::kTssCount) return;
    if (s.tss[stage][slot] != val) {
        s.tss[stage][slot] = val;
        gpu::MarkStateDirty(gpu::kDirtyRsTss);
    }
    const uint32_t ea = render_accuracy::addr::kD3dDeferredTss + stage * 0x80u + slot * 4u;
    if (safe_mem::CanAccess(ea, 4u)) {
        const uint32_t cur = kernel::R32(ea);
        if (cur != val) {
            render_accuracy::ScopedGuestTssGuard::NotifyWriteTssSlot(ea, cur);
            kernel::W32(ea, val);
        }
    }
}

void LoadPixelShaderIntoState(gpu::State& s, const std::shared_ptr<gpu::PixelShader>& ps) {
    s.ps = ps;
    const uint32_t pDev = safe_mem::Read32(render_accuracy::addr::kD3dDevicePtr, 0u);
    if (pDev && safe_mem::CanAccess(pDev + render_accuracy::addr::kDevPixelShader, 4u)) {
        kernel::W32(pDev + render_accuracy::addr::kDevPixelShader, ps ? ps->handle : 0u);
    }
    if (!ps) return;

    const uint32_t* d = ps->def;
    bool simple_changed = false;
    auto put = [&](uint32_t method, uint32_t v) {
        const uint32_t idx = method >> 2;
        if (s.simple[idx] != v) {
            s.simple[idx] = v;
            simple_changed = true;
        }
    };
    for (uint32_t i = 0; i < 8u; ++i) {
        put(gpu::kMPsAlphaInputs + i * 4u, d[0u + i]);
        put(gpu::kMPsConstant0 + i * 4u, d[10u + i]);
        put(gpu::kMPsConstant1 + i * 4u, d[18u + i]);
        put(gpu::kMPsAlphaOutputs + i * 4u, d[26u + i]);
        put(gpu::kMPsRgbInputs + i * 4u, d[34u + i]);
        put(gpu::kMPsRgbOutputs + i * 4u, d[45u + i]);
    }
    put(gpu::kMPsFinalAbcd, d[8]);
    put(gpu::kMPsFinalEfgh, d[9]);
    put(gpu::kMPsCompareMode, d[42]);
    put(gpu::kMPsFinalConstant0, d[43]);
    put(gpu::kMPsFinalConstant1, d[44]);
    put(gpu::kMPsCombinerCount, d[53]);
    put(gpu::kMPsDotMapping, d[55]);
    put(gpu::kMPsInputTexture, d[56]);
    if (simple_changed) gpu::MarkStateDirty(gpu::kDirtySimple);
    ApplyRenderState(s, gpu::kRsPsTextureModes, d[54]);

    if (safe_mem::CanAccess(render_accuracy::addr::kD3dRenderState, 57u * 4u)) {
        std::memcpy(kernel::HostPtr(render_accuracy::addr::kD3dRenderState), d, 57u * 4u);
    }
}

}  // namespace d3d_sync
}  // namespace game
