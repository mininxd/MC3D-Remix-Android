// Clean XACT-layer workaround for misidentified DSound GetMixBins stubs in game.cpp:
//   - game.cpp:476 (sub_003C2240 = IDirectSoundBuffer::GetMixBins) and
//     game.cpp:518 (sub_003C22D4 = CDirectSoundStream::GetMixBins) return S_OK without
//     writing to pMixBins, leaving uninitialized stack garbage in caller frames.
//   - Caller #1 (sub_0040AD79 -> sub_0040F566) is sanitized in xact_safety_hooks.cpp.
//   - Caller #2 (sub_0040FB49) is sanitized here before __imp__sub_0040FB49 runs.

#include <atomic>
#include <cstdint>
#include <cstring>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"

namespace {

// sub_0040FB49 allocates sub esp, 0xA8 with DSMIXBINS at [ebp-0x38] = [orig_esp-0xAC].
constexpr uint32_t kFb49StackZeroBytes = 0x100u;

std::atomic<uint64_t> g_set_output_sanitized{0};

}  // namespace

// CXACTVoice::SetOutputVoice(...) - direct caller of sub_003C2240 / sub_003C22D4.
// Zeroes its local stack frame ([esp-0x100 .. esp)) so its stack-allocated DSMIXBINS
// is guaranteed zeroed when game.cpp's stubbed GetMixBins returns S_OK without writing.
extern "C" void __imp__sub_0040FB49(X86Context& ctx, uint8_t* base);
extern "C" void sub_0040FB49(X86Context& ctx, uint8_t* base) {
    if (ctx.esp > kFb49StackZeroBytes &&
        game::safe_mem::CanAccess(ctx.esp - kFb49StackZeroBytes, kFb49StackZeroBytes)) {
        std::memset(kernel::HostPtr(ctx.esp - kFb49StackZeroBytes), 0, kFb49StackZeroBytes);
    }
    const uint64_t n = ++g_set_output_sanitized;
    if (n <= 4u) {
        LOGR("[OK] dsound_xact_hle: sanitized sub_0040FB49 stack frame before GetMixBins");
    }
    __imp__sub_0040FB49(ctx, base);
}

// Radio / Stream command diagnostic logging to app_logs.txt (read-only hooks, no state mutation).
extern "C" void __imp__sub_0021B350(X86Context& ctx, uint8_t* base);
extern "C" void sub_0021B350(X86Context& ctx, uint8_t* base) {
    const uint32_t this_va = ctx.ecx;
    const uint32_t arg0 = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t arg1 = game::safe_mem::Read32(ctx.esp + 8u, 0u);
    const uint32_t arg2 = game::safe_mem::Read32(ctx.esp + 12u, 0u);
    LOGR("[RADIO_CMD] PlaySwitch this=0x%08X arg0=0x%X arg1=0x%X arg2=0x%X",
         this_va, arg0, arg1, arg2);
    __imp__sub_0021B350(ctx, base);
}

extern "C" void __imp__sub_001C0F00(X86Context& ctx, uint8_t* base);
extern "C" void sub_001C0F00(X86Context& ctx, uint8_t* base) {
    const uint32_t this_va = ctx.ecx;
    const uint32_t handle = this_va ? game::safe_mem::Read32(this_va, 0u) : 0u;
    LOGR("[RADIO_CMD] QueueSTOP this=0x%08X handle=0x%08X", this_va, handle);
    __imp__sub_001C0F00(ctx, base);
}

extern "C" void __imp__sub_001C0DF0(X86Context& ctx, uint8_t* base);
extern "C" void sub_001C0DF0(X86Context& ctx, uint8_t* base) {
    const uint32_t this_va = ctx.ecx;
    const uint32_t handle = this_va ? game::safe_mem::Read32(this_va, 0u) : 0u;
    const uint32_t cue_idx = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t arg1 = game::safe_mem::Read32(ctx.esp + 8u, 0u);
    LOGR("[RADIO_CMD] QueuePLAY this=0x%08X handle=0x%08X cueIdx=%u arg1=0x%X",
         this_va, handle, cue_idx, arg1);
    __imp__sub_001C0DF0(ctx, base);
}

extern "C" void __imp__sub_0033A960(X86Context& ctx, uint8_t* base);
extern "C" void sub_0033A960(X86Context& ctx, uint8_t* base) {
    const uint32_t esi = ctx.ecx;
    const uint32_t xact_cue = esi ? game::safe_mem::Read32(esi + 0xB4u, 0u) : 0u;
    const uint16_t state = esi && game::safe_mem::CanAccess(esi + 0xB8u, 2u)
        ? kernel::R16(esi + 0xB8u) : 0u;
    const uint32_t arg0 = game::safe_mem::Read32(ctx.esp + 4u, 0u);
    const uint32_t arg1 = game::safe_mem::Read32(ctx.esp + 8u, 0u);
    LOGR("[RADIO_EXEC] AudioThreadPLAY obj=0x%08X state=0x%04X xactCue=0x%08X arg0=0x%X arg1=0x%X",
         esi, state, xact_cue, arg0, arg1);
    __imp__sub_0033A960(ctx, base);
}
