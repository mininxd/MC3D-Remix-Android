// Native MC3 Audio Options menu integration for selecting the Audio Engine (Auto / AAudio / OpenSL ES).

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "common/menu.h"
#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"

extern "C" void __imp__sub_0018F160(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_0018F0B0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00348BE0(X86Context& ctx, uint8_t* base);
extern "C" void __imp__sub_00348D70(X86Context& ctx, uint8_t* base);

namespace {

constexpr uint32_t kFnPlayerVehicleVolume = 0x0018F0B0u;
constexpr uint32_t kListStructMinBytes = 0x2B0u;
constexpr uint32_t kScratchBytes = 256u;
constexpr uint32_t kMaxAudioMenuItems = 16u;

std::atomic<uint32_t> g_audio_list_va{0u};
std::atomic<uint32_t> g_audio_screen_va{0u};
std::atomic<uint32_t> g_audio_engine_handle{0u};
std::atomic<uint32_t> g_audio_engine_idx{UINT32_MAX};

struct SavedRegs {
    uint32_t esp, eax, ebx, ecx, edx, esi, edi, ebp;

    static SavedRegs Save(const X86Context& ctx) {
        return {ctx.esp, ctx.eax, ctx.ebx, ctx.ecx, ctx.edx, ctx.esi, ctx.edi, ctx.ebp};
    }

    void Restore(X86Context& ctx) const {
        ctx.esp = esp;
        ctx.eax = eax;
        ctx.ebx = ebx;
        ctx.ecx = ecx;
        ctx.edx = edx;
        ctx.esi = esi;
        ctx.edi = edi;
        ctx.ebp = ebp;
    }
};

void WriteGuestUtf16Ascii(uint32_t guest_va, const char* text, size_t max_chars) {
    if (!max_chars) return;
    auto* dst = static_cast<uint16_t*>(kernel::HostPtr(guest_va));
    size_t i = 0;
    for (; text[i] != '\0' && i + 1 < max_chars; ++i) {
        dst[i] = static_cast<uint8_t>(text[i]);
    }
    dst[i] = 0u;
}

bool FindAudioEngineRow(app::rows::Row* out_row) {
    size_t count = 0;
    const app::rows::Row* general = app::rows::Page(2, &count);
    if (!general) return false;
    for (size_t i = 0; i < count; ++i) {
        if (general[i].label && std::strcmp(general[i].label, "AUDIO ENGINE") == 0) {
            *out_row = general[i];
            return true;
        }
    }
    return false;
}

std::string FormatAudioEngineLabel(int step) {
    app::rows::Row row{};
    if (!FindAudioEngineRow(&row)) return "Audio Engine: Automatic";
    const std::string val = app::rows::Value(row, step);
    if (val == "OPENSL ES") return "Audio Engine: OpenSL ES";
    if (val == "AAUDIO") return "Audio Engine: AAudio";
    return "Audio Engine: Auto";
}

bool IsValidMenuItemHandle(uint32_t handle) {
    if (!handle || !game::safe_mem::CanAccess(handle, 0x10u)) return false;
    const uint32_t cols_ptr = game::safe_mem::Read32(handle + 0x08u, 0u);
    if (!cols_ptr || !game::safe_mem::CanAccess(cols_ptr + 0x10u, 4u)) return false;
    const uint32_t str_buf = game::safe_mem::Read32(cols_ptr + 0x10u, 0u);
    return str_buf && game::safe_mem::CanAccess(str_buf, 4u);
}

void AppendAudioEngineRow(X86Context& ctx, uint8_t* base, uint32_t screen_va) {
    g_audio_list_va.store(0u, std::memory_order_relaxed);
    g_audio_screen_va.store(0u, std::memory_order_relaxed);
    g_audio_engine_handle.store(0u, std::memory_order_relaxed);
    g_audio_engine_idx.store(UINT32_MAX, std::memory_order_relaxed);

    if (!screen_va || !game::safe_mem::CanAccess(screen_va, 0x100u)) return;
    const uint32_t list_va = game::safe_mem::Read32(screen_va + 0xFCu, 0u);
    if (!list_va || !game::safe_mem::CanAccess(list_va, kListStructMinBytes)) return;
    const uint32_t active_list = game::safe_mem::Read32(list_va + 0x258u, 0xFFFFFFFFu);
    if (active_list >= 4u) return;
    const uint32_t row_idx = game::safe_mem::Read32(list_va + active_list * 4u + 0x238u, kMaxAudioMenuItems);
    if (row_idx >= kMaxAudioMenuItems || ctx.esp <= kScratchBytes + 64u) return;

    const SavedRegs saved = SavedRegs::Save(ctx);
    const uint32_t scratch_va = saved.esp - kScratchBytes;
    if (!game::safe_mem::CanAccess(scratch_va, kScratchBytes)) return;

    ctx.esp = scratch_va;
    // Match sub_0018F160's row 4 layout: { obj=screen_va, fn=0x18F0B0, param=0, cb_type=4 } with row_type=2.
    X86_PUSH32(4u);
    X86_PUSH32(0u);
    X86_PUSH32(kFnPlayerVehicleVolume);
    X86_PUSH32(screen_va);
    X86_PUSH32(2u);
    X86_PUSH32(0u);
    X86_PUSH32(row_idx);
    ctx.ecx = list_va;
    X86_PUSH32(0u);
    __imp__sub_00348BE0(ctx, base);

    const uint32_t handle = ctx.eax;
    if (handle != 0u && game::safe_mem::CanAccess(handle, 16u)) {
        ctx.esp = scratch_va;
        const std::string label = FormatAudioEngineLabel(0);
        WriteGuestUtf16Ascii(scratch_va, label.c_str(), kScratchBytes / 2u);
        X86_PUSH32(scratch_va);
        X86_PUSH32(2u);
        X86_PUSH32(handle);
        ctx.ecx = list_va;
        X86_PUSH32(0u);
        __imp__sub_00348D70(ctx, base);

        g_audio_list_va.store(list_va, std::memory_order_relaxed);
        g_audio_screen_va.store(screen_va, std::memory_order_relaxed);
        g_audio_engine_handle.store(handle, std::memory_order_relaxed);
        g_audio_engine_idx.store(row_idx, std::memory_order_relaxed);
    }

    saved.Restore(ctx);
}

}  // namespace

// sub_0018F160() - Audio Options populate, __thiscall ret 0
extern "C" void sub_0018F160(X86Context& ctx, uint8_t* base) {
    const uint32_t screen_va = ctx.ecx;
    __imp__sub_0018F160(ctx, base);
    AppendAudioEngineRow(ctx, base, screen_va);
}

// sub_0018F0B0(step) - Audio Options callback (Player Vehicle Volume & Audio Engine), __thiscall ret 0x04
extern "C" void sub_0018F0B0(X86Context& ctx, uint8_t* base) {
    const uint32_t screen_va = ctx.ecx;
    const uint32_t expected_list = g_audio_list_va.load(std::memory_order_relaxed);
    const uint32_t expected_idx = g_audio_engine_idx.load(std::memory_order_relaxed);
    const uint32_t handle = g_audio_engine_handle.load(std::memory_order_relaxed);

    if (screen_va && screen_va == g_audio_screen_va.load(std::memory_order_relaxed) &&
        expected_list && expected_idx != UINT32_MAX &&
        game::safe_mem::CanAccess(screen_va, 0x100u)) {
        const uint32_t list_va = game::safe_mem::Read32(screen_va + 0xFCu, 0u);
        if (list_va == expected_list && game::safe_mem::CanAccess(list_va, kListStructMinBytes)) {
            const uint32_t col = game::safe_mem::Read32(list_va + 0x25Cu, 0u);
            const uint32_t sel_idx = (col < 4u)
                ? game::safe_mem::Read32(list_va + (col << 4) + 0x268u, UINT32_MAX)
                : UINT32_MAX;
            if (sel_idx == expected_idx) {
                const int32_t raw_dir = static_cast<int32_t>(game::safe_mem::Read32(ctx.esp + 4u, 1u));
                const int step = (raw_dir < 0) ? -1 : 1;
                const std::string label = FormatAudioEngineLabel(step);

                if (handle && IsValidMenuItemHandle(handle) && ctx.esp > kScratchBytes + 64u) {
                    const SavedRegs saved = SavedRegs::Save(ctx);
                    const uint32_t scratch_va = saved.esp - kScratchBytes;
                    if (game::safe_mem::CanAccess(scratch_va, kScratchBytes)) {
                        ctx.esp = scratch_va;
                        WriteGuestUtf16Ascii(scratch_va, label.c_str(), kScratchBytes / 2u);
                        X86_PUSH32(scratch_va);
                        X86_PUSH32(2u);
                        X86_PUSH32(handle);
                        ctx.ecx = list_va;
                        X86_PUSH32(0u);
                        __imp__sub_00348D70(ctx, base);
                    }
                    saved.Restore(ctx);
                }
                if (game::safe_mem::CanAccess(list_va + 0x331u, 1u)) {
                    X86_MEM8(list_va + 0x331u) = 1u;
                }
                ctx.esp += 8u;  // __thiscall ret 0x04
                return;
            }
        }
    }

    __imp__sub_0018F0B0(ctx, base);
}
