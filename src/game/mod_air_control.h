#pragma once

#include <algorithm>
#include <cmath>

namespace game::mods::vehicle {

inline constexpr float kRadians = 0.01745329252f;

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
