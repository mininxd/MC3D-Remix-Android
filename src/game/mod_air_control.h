#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cpu/x86_context.h"

namespace game::mods::vehicle {

inline constexpr float kRadians = 0.01745329252f;

// At 0x344A8A the alternate integrator overwrites its stack argument with
// squared linear speed. The three multiplies at 0x344BC8..0x344BEC use XMM7.
inline float RotationStepSeconds(uint32_t return_pc, const X86Context& ctx, float frame_dt) {
    if (return_pc == 0x003447B0u) return frame_dt;
    if (return_pc != 0x00344C08u) return 0.0f;
    float dt;
    std::memcpy(&dt, &ctx.xmm[7], sizeof(dt));
    return dt;
}

struct AirRate {
    float direction, minimum, multiplier, limit;

    // Rates are in radians per simulation second. Cap a whole tick below half
    // a revolution so successive orientations still identify the direction.
    static AirRate FromInput(float input, float scale, float minimum_dps, float dt) {
        return {input > 0.0f ? -1.0f : 1.0f,
                std::abs(input) * std::clamp(minimum_dps, 0.0f, 720.0f) * kRadians,
                std::clamp(scale, 1.0f, 3.0f),
                std::min(1440.0f, 150.0f / dt) * kRadians};
    }

    float Target(float native_rate) const {
        const float aligned = std::max(minimum, direction * native_rate);
        return direction * std::min(aligned * multiplier, limit);
    }
};

}  // namespace game::mods::vehicle
