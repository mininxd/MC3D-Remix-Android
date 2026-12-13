// Audio balance, gear-shift volume attenuator, mute/reverb-fallback prevention, HUD null guard, and NPC horn rate limiting.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>

#include "cpu/x86_context.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"

namespace {

constexpr float kPlayerShiftMaxVol = 0.25f;  // -12 dB cap on own-car shift up / shift down one-shots

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void WriteU8Safe(uint32_t va, uint8_t val) {
    if (!game::safe_mem::CanAccess(va, 1u)) return;
    std::memcpy(kernel::HostPtr(va), &val, 1u);
}

void WriteF32Safe(uint32_t va, float val) {
    if (!game::safe_mem::CanAccess(va, 4u)) return;
    std::memcpy(kernel::HostPtr(va), &val, 4u);
}

// Clamps own-car gear shift up/down audOneShot ([vehAudio+0x40]) and its active child audSound ([+0x20]).
void ClampPlayerShiftOneShot(uint32_t veh_audio, float max_vol) {
    if (!veh_audio || !game::safe_mem::CanAccess(veh_audio, 0x48u)) return;
    if (game::safe_mem::Read8(veh_audio + 0x10u, 0u) == 0u) return;

    const uint32_t shift_obj = game::safe_mem::Read32(veh_audio + 0x40u, 0u);
    if (!shift_obj || !game::safe_mem::CanAccess(shift_obj, 0x24u)) return;

    const float obj_vol = game::safe_mem::ReadF32(shift_obj + 0x18u, max_vol);
    if (std::isfinite(obj_vol) && obj_vol > max_vol) {
        WriteF32Safe(shift_obj + 0x18u, max_vol);
    }

    const uint32_t child_snd = game::safe_mem::Read32(shift_obj + 0x20u, 0u);
    if (child_snd && game::safe_mem::CanAccess(child_snd, 0x70u)) {
        const float child_vol = game::safe_mem::ReadF32(child_snd + 0x24u, 0.0f);
        if (std::isfinite(child_vol) && child_vol > max_vol) {
            WriteF32Safe(child_snd + 0x24u, max_vol);
            const uint8_t flags = game::safe_mem::Read8(child_snd + 0x10u, 0u);
            WriteU8Safe(child_snd + 0x10u, static_cast<uint8_t>(flags | 0x01u));
        }
    }
}

// Boosts active audLoopSlice child audSound entries for local player engine/supercharger clarity
// without pushing the mix into limiter clipping.
void BoostAudLoopSlice(uint32_t slice_va, float mul, float floor_bias) {
    if (!slice_va || !game::safe_mem::CanAccess(slice_va, 0x34u)) return;
    const uint32_t data_va = game::safe_mem::Read32(slice_va + 0x04u, 0u);
    if (!data_va || !game::safe_mem::CanAccess(data_va, 0x38u)) return;
    const uint32_t count = game::safe_mem::Read32(data_va + 0x34u, 0u);
    if (count == 0u || count > 32u) return;
    const uint32_t snd_array = game::safe_mem::Read32(slice_va + 0x30u, 0u);
    if (!snd_array || !game::safe_mem::CanAccess(snd_array, count * 4u)) return;

    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t snd = game::safe_mem::Read32(snd_array + i * 4u, 0u);
        if (!snd || !game::safe_mem::CanAccess(snd, 0x70u)) continue;
        const float cur = game::safe_mem::ReadF32(snd + 0x24u, 0.0f);
        if (!std::isfinite(cur) || cur <= 0.005f || cur >= 0.99f) continue;
        const float boosted = std::clamp(cur * mul + floor_bias, 0.0f, 1.0f);
        if (boosted > cur + 0.002f) {
            WriteF32Safe(snd + 0x24u, boosted);
            const uint8_t flags = game::safe_mem::Read8(snd + 0x10u, 0u);
            WriteU8Safe(snd + 0x10u, static_cast<uint8_t>(flags | 0x01u));
        }
    }
}

constexpr int64_t kGlobalHornCooldownMs = 4500;
constexpr int64_t kSlotHornCooldownMs = 12000;
constexpr float kMaxHornDurationSec = 0.90f;

std::mutex g_horn_mu;
int64_t g_last_any_horn_ms = 0;
std::unordered_map<uint32_t, int64_t> g_horn_slot_ms;

}  // namespace

// sub_0010B060(dt) - vehAudio gear shift up/down & exhaust update, __thiscall ret 0x04
extern "C" void __imp__sub_0010B060(X86Context& ctx, uint8_t* base);
extern "C" void sub_0010B060(X86Context& ctx, uint8_t* base) {
    const uint32_t veh_audio = ctx.ecx;
    ClampPlayerShiftOneShot(veh_audio, kPlayerShiftMaxVol);
    __imp__sub_0010B060(ctx, base);
    ClampPlayerShiftOneShot(veh_audio, kPlayerShiftMaxVol);
}

// sub_0010B320(name) / sub_0010B370(name) - __thiscall ret 0x04
// Guard against NULL HUD / invalid vehAudio pointers during Career races (moved from cheats_hook.cpp).
extern "C" void __imp__sub_0010B320(X86Context& ctx, uint8_t* base);
extern "C" void sub_0010B320(X86Context& ctx, uint8_t* base) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx + 0x48u, 8u)) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0010B320(ctx, base);
}

extern "C" void __imp__sub_0010B370(X86Context& ctx, uint8_t* base);
extern "C" void sub_0010B370(X86Context& ctx, uint8_t* base) {
    if (!ctx.ecx || !game::safe_mem::CanAccess(ctx.ecx + 0x48u, 8u)) {
        ctx.esp += 8u;
        return;
    }
    __imp__sub_0010B370(ctx, base);
}

// sub_0010C9A0() - vehAudio::Update(), __thiscall ret 0
// Gently boosts player car engine loops ([esi+0x50], [esi+0x54], and matching-vtable [esi+0x74]).
extern "C" void __imp__sub_0010C9A0(X86Context& ctx, uint8_t* base);
extern "C" void sub_0010C9A0(X86Context& ctx, uint8_t* base) {
    const uint32_t veh_audio = ctx.ecx;
    __imp__sub_0010C9A0(ctx, base);

    if (!veh_audio || !game::safe_mem::CanAccess(veh_audio, 0x78u)) return;
    if (game::safe_mem::Read8(veh_audio + 0x10u, 0u) == 0u) return;

    const uint32_t slice50 = game::safe_mem::Read32(veh_audio + 0x50u, 0u);
    const uint32_t slice54 = game::safe_mem::Read32(veh_audio + 0x54u, 0u);
    const uint32_t slice74 = game::safe_mem::Read32(veh_audio + 0x74u, 0u);

    BoostAudLoopSlice(slice50, 1.22f, 0.02f);
    BoostAudLoopSlice(slice54, 1.22f, 0.02f);
    if (slice74 && slice50 &&
        game::safe_mem::CanAccess(slice74, 4u) &&
        game::safe_mem::CanAccess(slice50, 4u) &&
        game::safe_mem::Read32(slice74, 0u) == game::safe_mem::Read32(slice50, 0u)) {
        BoostAudLoopSlice(slice74, 1.15f, 0.01f);
    }
}

// sub_0006E1E0() - ambient traffic horn update, __thiscall ret 0
// Rate-limits NPC horn spam globally and per-vehicle slot while shortening individual honks.
extern "C" void __imp__sub_0006E1E0(X86Context& ctx, uint8_t* base);
extern "C" void sub_0006E1E0(X86Context& ctx, uint8_t* base) {
    const uint32_t horn_va = ctx.ecx;
    if (!horn_va || !game::safe_mem::CanAccess(horn_va, 0x4Cu)) {
        __imp__sub_0006E1E0(ctx, base);
        return;
    }

    const float prev_timer = game::safe_mem::ReadF32(horn_va + 0x0Cu, 0.0f);
    const uint32_t snd = game::safe_mem::Read32(horn_va + 0x48u, 0u);
    const bool snd_stopped =
        (!snd || !game::safe_mem::CanAccess(snd, 0x70u) ||
         game::safe_mem::Read8(snd + 0x6Cu, 1u) != 0u);
    const int64_t now = NowMs();

    bool blocked = false;
    {
        std::lock_guard<std::mutex> lock(g_horn_mu);
        if (g_horn_slot_ms.size() > 64u) g_horn_slot_ms.clear();
        const auto it = g_horn_slot_ms.find(horn_va);
        const int64_t slot_last = (it != g_horn_slot_ms.end()) ? it->second : 0;
        const bool global_cool = (g_last_any_horn_ms != 0) && (now - g_last_any_horn_ms < kGlobalHornCooldownMs);
        const bool slot_cool = (slot_last != 0) && (now - slot_last < kSlotHornCooldownMs);
        blocked = (global_cool || slot_cool);
        if (blocked && prev_timer <= 0.0f && snd_stopped) {
            ctx.esp += 4u;
            return;
        }
    }

    __imp__sub_0006E1E0(ctx, base);

    const float new_timer = game::safe_mem::ReadF32(horn_va + 0x0Cu, 0.0f);
    if (std::isfinite(new_timer) && new_timer > prev_timer + 0.05f) {
        std::lock_guard<std::mutex> lock(g_horn_mu);
        const auto it = g_horn_slot_ms.find(horn_va);
        const int64_t slot_last = (it != g_horn_slot_ms.end()) ? it->second : 0;
        const bool global_cool = (g_last_any_horn_ms != 0) && (now - g_last_any_horn_ms < kGlobalHornCooldownMs);
        const bool slot_cool = (slot_last != 0) && (now - slot_last < kSlotHornCooldownMs);
        if (global_cool || slot_cool) {
            // Re-triggered mid-honk: restore previous decay timer so the horn stops cleanly.
            WriteF32Safe(horn_va + 0x0Cu, std::max(0.0f, prev_timer));
        } else {
            g_last_any_horn_ms = now;
            g_horn_slot_ms[horn_va] = now;
            WriteF32Safe(horn_va + 0x0Cu, std::min(new_timer, kMaxHornDurationSec));
        }
    }
}
