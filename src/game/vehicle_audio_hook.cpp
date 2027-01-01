#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "cpu/x86_context.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"

namespace {

void WriteFloat(uint32_t address, float value) {
    std::memcpy(kernel::HostPtr(address), &value, sizeof(value));
}

void ClampPlayerShift(uint32_t vehicle_audio) {
    using namespace game::safe_mem;
    if (!CanAccess(vehicle_audio, 0x48u) || !Read8(vehicle_audio + 0x10u)) return;
    const uint32_t shift = Read32(vehicle_audio + 0x40u);
    if (!CanAccess(shift, 0x24u)) return;

    constexpr float kMaxShiftVolume = 0.25f;
    const float volume = ReadF32(shift + 0x18u);
    if (std::isfinite(volume) && volume > kMaxShiftVolume) {
        WriteFloat(shift + 0x18u, kMaxShiftVolume);
    }
    const uint32_t sound = Read32(shift + 0x20u);
    if (!CanAccess(sound, 0x28u)) return;
    const float child_volume = ReadF32(sound + 0x24u);
    if (std::isfinite(child_volume) && child_volume > kMaxShiftVolume) {
        WriteFloat(sound + 0x24u, kMaxShiftVolume);
        *static_cast<uint8_t*>(kernel::HostPtr(sound + 0x10u)) |= 1u;
    }
}

class TrafficHornGate {
public:
    bool Blocked(uint64_t key, int64_t now) const {
        if (has_honked_ && now - last_horn_ < 2000) return true;
        for (const auto& slot : slots_) {
            if (slot.used && slot.key == key && now - slot.time < 8000) return true;
        }
        return false;
    }

    void Played(uint64_t key, int64_t now) {
        has_honked_ = true;
        last_horn_ = now;
        Slot* oldest = &slots_.front();
        for (auto& slot : slots_) {
            if (slot.used && slot.key == key) {
                slot.time = now;
                return;
            }
            if (!slot.used || (oldest->used && slot.time < oldest->time)) oldest = &slot;
        }
        *oldest = {key, now, true};
    }

private:
    struct Slot {
        uint64_t key = 0;
        int64_t time = 0;
        bool used = false;
    };
    std::array<Slot, 128> slots_{};
    int64_t last_horn_ = 0;
    bool has_honked_ = false;
};

TrafficHornGate g_traffic_horns;
std::recursive_mutex g_traffic_horn_lock;

}  // namespace

extern "C" void __imp__sub_0010B060(X86Context& ctx, uint8_t* base);
extern "C" void sub_0010B060(X86Context& ctx, uint8_t* base) {
    const uint32_t vehicle_audio = ctx.ecx;
    // Clamp the one-shot before its update copies the gain to the newly started child.
    ClampPlayerShift(vehicle_audio);
    __imp__sub_0010B060(ctx, base);
    ClampPlayerShift(vehicle_audio);
}

extern "C" void __imp__sub_0006E1E0(X86Context& ctx, uint8_t* base);
extern "C" void sub_0006E1E0(X86Context& ctx, uint8_t* base) {
    using namespace game::safe_mem;
    const uint32_t horn = ctx.ecx;
    if (!CanAccess(horn, 0x4cu)) {
        __imp__sub_0006E1E0(ctx, base);
        return;
    }
    const uint32_t sound = Read32(horn + 0x48u);
    if (!CanAccess(sound, 0x70u)) {
        __imp__sub_0006E1E0(ctx, base);
        return;
    }

    std::lock_guard<std::recursive_mutex> lock(g_traffic_horn_lock);
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const uint64_t key = (uint64_t(horn) << 32u) | sound;
    const bool blocked = g_traffic_horns.Blocked(key, now);
    const uint32_t obstacle = Read32(horn + 0x08u);
    const float previous_timer = ReadF32(horn + 0x0cu);
    const bool was_stopped = Read8(sound + 0x6cu) != 0u;

    // Hide only the retrigger input; the native update must still move and stop an active horn.
    if (blocked) kernel::W32(horn + 0x08u, 0u);
    if (!std::isfinite(previous_timer)) WriteFloat(horn + 0x0cu, 0.0f);
    else if (previous_timer > 0.9f) WriteFloat(horn + 0x0cu, 0.9f);
    __imp__sub_0006E1E0(ctx, base);
    if (blocked) kernel::W32(horn + 0x08u, obstacle);

    const float timer = ReadF32(horn + 0x0cu);
    if (std::isfinite(timer) && timer > 0.9f) WriteFloat(horn + 0x0cu, 0.9f);
    if (!blocked && was_stopped && Read8(sound + 0x6cu) == 0u) {
        g_traffic_horns.Played(key, now);
    }
}
