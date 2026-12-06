#pragma once
// Lazy copy-on-write RAII guard preserving guest deferred D3D TSS (0x4228E0) and
// RS (PS texture modes, lighting, fog) RAM across a draw. Zero work when nothing mutates.

#include <cstdint>
#include <cstring>

#include "game/guest_mem_safe.h"
#include "game/render_accuracy_internal.h"
#include "gpu/state.h"
#include "kernel/kernel.h"

namespace game {
namespace render_accuracy {

class ScopedGuestTssGuard {
public:
    ScopedGuestTssGuard() : prev_(ActiveSlot()) {
        ActiveSlot() = this;
    }

    ~ScopedGuestTssGuard() {
        ActiveSlot() = prev_;
        if (has_tss_ && safe_mem::CanAccess(addr::kD3dDeferredTss, kTssBytes)) {
            std::memcpy(kernel::HostPtr(addr::kD3dDeferredTss), saved_tss_, kTssBytes);
        } else if (tss_slot_count_ > 0u) {
            for (uint32_t i = tss_slot_count_; i > 0u; --i) {
                const TssSlot& sl = tss_slots_[i - 1u];
                kernel::W32(sl.ea, sl.val);
            }
        }
        if (has_ps_modes_) {
            const uint32_t rs_ea = addr::kD3dRenderState + gpu::kRsPsTextureModes * 4u;
            if (safe_mem::CanAccess(rs_ea, 4u)) kernel::W32(rs_ea, saved_ps_modes_);
        }
        if (has_lighting_) {
            const uint32_t lit_ea = addr::kD3dRenderState + gpu::kRsLighting * 4u;
            if (safe_mem::CanAccess(lit_ea, 4u)) kernel::W32(lit_ea, saved_lighting_);
        }
        if (has_fog_enable_) {
            const uint32_t fog_ea = addr::kD3dRenderState + gpu::kRsFogEnable * 4u;
            if (safe_mem::CanAccess(fog_ea, 4u)) kernel::W32(fog_ea, saved_fog_enable_);
        }
    }

    static void NotifyWriteTss() {
        if (auto* g = ActiveSlot()) g->SaveTss();
    }

    static void NotifyWriteTssSlot(uint32_t ea, uint32_t old_val) {
        if (auto* g = ActiveSlot()) g->SaveTssSlot(ea, old_val);
    }

    static void NotifyWriteRs(uint32_t rs) {
        auto* g = ActiveSlot();
        if (!g) return;
        if (rs == gpu::kRsPsTextureModes) g->SavePsModes();
        else if (rs == gpu::kRsLighting) g->SaveLighting();
        else if (rs == gpu::kRsFogEnable) g->SaveFogEnable();
    }

    ScopedGuestTssGuard(const ScopedGuestTssGuard&) = delete;
    ScopedGuestTssGuard& operator=(const ScopedGuestTssGuard&) = delete;

private:
    static ScopedGuestTssGuard*& ActiveSlot() {
        static thread_local ScopedGuestTssGuard* active = nullptr;
        return active;
    }

    void SaveTss() {
        if (has_tss_) return;
        if (safe_mem::CanAccess(addr::kD3dDeferredTss, kTssBytes)) {
            std::memcpy(saved_tss_, kernel::HostPtr(addr::kD3dDeferredTss), kTssBytes);
            for (uint8_t i = 0; i < tss_slot_count_; ++i) {
                const uint32_t off = tss_slots_[i].ea - addr::kD3dDeferredTss;
                if (off + 4u <= kTssBytes) {
                    std::memcpy(saved_tss_ + off, &tss_slots_[i].val, 4u);
                }
            }
            has_tss_ = true;
            tss_slot_count_ = 0u;
        }
    }

    void SaveTssSlot(uint32_t ea, uint32_t old_val) {
        if (has_tss_) return;
        for (uint8_t i = 0; i < tss_slot_count_; ++i) {
            if (tss_slots_[i].ea == ea) return;
        }
        if (tss_slot_count_ < kMaxSparseTssSlots) {
            tss_slots_[tss_slot_count_++] = {ea, old_val};
            return;
        }
        SaveTss();
    }

    void SavePsModes() {
        if (has_ps_modes_) return;
        const uint32_t rs_ea = addr::kD3dRenderState + gpu::kRsPsTextureModes * 4u;
        if (safe_mem::CanAccess(rs_ea, 4u)) {
            saved_ps_modes_ = kernel::R32(rs_ea);
            has_ps_modes_ = true;
        }
    }

    void SaveLighting() {
        if (has_lighting_) return;
        const uint32_t lit_ea = addr::kD3dRenderState + gpu::kRsLighting * 4u;
        if (safe_mem::CanAccess(lit_ea, 4u)) {
            saved_lighting_ = kernel::R32(lit_ea);
            has_lighting_ = true;
        }
    }

    void SaveFogEnable() {
        if (has_fog_enable_) return;
        const uint32_t fog_ea = addr::kD3dRenderState + gpu::kRsFogEnable * 4u;
        if (safe_mem::CanAccess(fog_ea, 4u)) {
            saved_fog_enable_ = kernel::R32(fog_ea);
            has_fog_enable_ = true;
        }
    }

    struct TssSlot {
        uint32_t ea;
        uint32_t val;
    };
    static constexpr uint32_t kTssBytes = 4u * 0x80u;
    static constexpr uint8_t kMaxSparseTssSlots = 16u;
    ScopedGuestTssGuard* prev_ = nullptr;
    TssSlot tss_slots_[kMaxSparseTssSlots]{};
    uint8_t saved_tss_[kTssBytes];
    uint32_t saved_ps_modes_ = 0;
    uint32_t saved_lighting_ = 0;
    uint32_t saved_fog_enable_ = 0;
    uint8_t tss_slot_count_ = 0;
    bool has_tss_ = false;
    bool has_ps_modes_ = false;
    bool has_lighting_ = false;
    bool has_fog_enable_ = false;
};

}  // namespace render_accuracy
}  // namespace game
