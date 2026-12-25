#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cpu/x86_context.h"

namespace game::mods::vehicle {

inline constexpr float kRadians = 0.01745329252f;

inline float Dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

struct AirAngles {
    float roll, flip;
};

struct AirBasis {
    float right[3]{}, up[3]{}, back[3]{};

    // Use the axes at the start of the tick for every physics substep.
    AirAngles Project(const float rotation[3]) const {
        return {-Dot(back, rotation), Dot(right, rotation)};
    }

    // When coasting, recover one axis-angle vector from the relative pose.
    // Separate pitch and roll atan2s both overcount a diagonal turn.
    AirAngles DeltaTo(const AirBasis& next) const {
        const float x = Dot(back, next.up) - Dot(up, next.back);
        const float y = Dot(right, next.back) - Dot(back, next.right);
        const float z = Dot(up, next.right) - Dot(right, next.up);
        const float twice_sin = std::sqrt(x * x + y * y + z * z);
        const float twice_cos = Dot(right, next.right) + Dot(up, next.up) + Dot(back, next.back) - 1.0f;
        if (twice_sin < 1e-6f) return {};
        const float scale = std::atan2(twice_sin, twice_cos) / twice_sin;
        return {-z * scale, x * scale};
    }
};

// At 0x344A8A the alternate integrator overwrites its stack argument with
// squared linear speed. The three multiplies at 0x344BC8..0x344BEC use XMM7.
inline float RotationStepSeconds(uint32_t return_pc, const X86Context& ctx, float frame_dt) {
    if (return_pc == 0x003447B0u) return frame_dt;
    if (return_pc != 0x00344C08u) return 0.0f;
    float dt;
    std::memcpy(&dt, &ctx.xmm[7], sizeof(dt));
    return dt;
}

// A clean takeoff can start one turn. A short bounce cannot rearm it.
struct AiAirTrick {
    float grounded = 0.0f;
    float remaining = 0.0f;
    unsigned sequence = 0;
    bool flip = false;
    float direction = 1.0f;

    float Step(bool airborne, float dt, float up_y, float vertical_speed, unsigned slot) {
        if (!(dt > 0.0f && dt <= 0.25f) || !std::isfinite(up_y) || !std::isfinite(vertical_speed)) {
            grounded = remaining = 0.0f;
            return 0.0f;
        }
        if (!airborne) {
            remaining = 0.0f;
            grounded = std::min(grounded + dt, 0.15f);
            return 0.0f;
        }
        if (grounded >= 0.15f && up_y >= 0.8f && vertical_speed >= 5.0f) {
            const auto choice = slot + sequence++;
            flip = (choice & 1u) != 0;
            direction = (choice & 2u) ? -1.0f : 1.0f;
            remaining = 360.0f;
        }
        grounded = 0.0f;
        const float degrees = std::min(remaining, 720.0f * dt);
        remaining -= degrees;
        return direction * degrees * kRadians;
    }
};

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
