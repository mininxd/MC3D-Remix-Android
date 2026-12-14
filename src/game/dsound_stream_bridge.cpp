#include "game/dsound_stream_bridge.h"

#include <atomic>
#include <cstdint>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "cpu/x86_ops.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"

// SYM_DirectSoundCreateStream in generated/game/image_symbols.h
extern "C" void sub_003C391A(X86Context& ctx, uint8_t* base);
X86_EXTERN_FUNC(__imp__sub_00407F5F);

namespace game {
namespace dsound_bridge {

namespace {

std::atomic<uint64_t> g_streams_created{0};

}  // namespace

void LogBridgeStats() {
    LOGI("dsound_bridge: createdStreams=%llu", static_cast<unsigned long long>(g_streams_created.load()));
}

}  // namespace dsound_bridge
}  // namespace game

// Strong override for B003B: IDirectSound::CreateSoundStream(this, pdssd, ppStream, pUnkOuter)
// XDK stdcall 4 args -> ret 0x10 (esp += 20). Forwards directly to HLE DirectSoundCreateStream(pdssd, ppStream).
X86_FUNC(sub_003C36E9) {
    const uint32_t saved_esp = ctx.esp;
    const uint32_t pdssd = game::safe_mem::Read32(saved_esp + 0x08u, 0u);
    const uint32_t pp_stream = game::safe_mem::Read32(saved_esp + 0x0Cu, 0u);

    if (!pdssd || !pp_stream || !game::safe_mem::CanAccess(pp_stream, 4u)) {
        ctx.eax = 0x80070057u;  // E_INVALIDARG
        ctx.esp = saved_esp + 20u;
        return;
    }

    // Build 2-arg stdcall frame for sub_003C391A(pdssd, ppStream)
    X86_PUSH32(pp_stream);
    X86_PUSH32(pdssd);
    X86_PUSH32(0x003C370Au);
    sub_003C391A(ctx, base);

    const uint32_t hr = ctx.eax;
    const uint32_t created_obj = game::safe_mem::Read32(pp_stream, 0u);
    const uint64_t n = ++game::dsound_bridge::g_streams_created;
    if (hr != 0u) {
        LOGW("dsound_bridge: IDirectSound::CreateSoundStream #%llu pdssd=0x%08X -> obj=0x%08X hr=0x%08X",
             static_cast<unsigned long long>(n), pdssd, created_obj, hr);
    }

    ctx.esp = saved_esp + 20u;
}

// Strong override for XACT WaveBank::GetPacketSize (sub_00407F5F, __thiscall ret 0x08).
// For 44.1 kHz stereo WMA radio tracks (mx.xwb), XACT computes 500ms * 176400 B/s = 90,112 bytes
// per packet (11 * 8192), forcing WmaCreateDecoder to read a 720 KB lookahead buffer and
// synchronously decode 180 KB (1.02s) of WMA on the main thread on every radio track switch.
// Clamping to XACT's own native 16,384-byte (0x4000 = 2 * 8192 = 8 sectors, 128 KB lookahead)
// WMA packet size keeps ~186ms double-buffered audio while cutting radio-switch stutter by ~5.5x.
X86_FUNC(sub_00407F5F) {
    __imp__sub_00407F5F(ctx, base);
    if (ctx.eax >= 65536u && (ctx.eax % 2048u) == 0u) {
        ctx.eax = 0x4000u;  // 16,384 bytes (93ms/pkt, 186ms total double-buffered)
    }
}
