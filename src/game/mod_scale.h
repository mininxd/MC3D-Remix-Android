#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

struct X86Context;

namespace game::mods {

using Matrix34 = std::array<float, 12>;

struct Scale3 {
    float x = 1.0f, y = 1.0f, z = 1.0f;

    bool Validate() {
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        x = std::clamp(x, 0.01f, 100.0f);
        y = std::clamp(y, 0.01f, 100.0f);
        z = std::clamp(z, 0.01f, 100.0f);
        return true;
    }

    Matrix34 World(float angle, float px, float py, float pz) const {
        const float c = std::cos(angle), s = std::sin(angle);
        return {c * x, 0, -s * x, 0, y, 0, s * z, 0, c * z, px, py, pz};
    }
};

namespace vehicle {

bool SetScale(Scale3 scale);
Scale3 GetScale();

// The car and its wheels have separate world matrices. Scale each part's
// axes and offset in the same car frame, including when the wheels steer.
struct CarScale {
    Matrix34 frame;
    Scale3 scale;

    bool Transform(Matrix34& part) const {
        const float factors[] = {scale.x - 1, scale.y - 1, scale.z - 1};
        for (int row = 0; row < 12; row += 3) {
            float delta[3];
            for (int k = 0; k < 3; ++k) {
                delta[k] = part[row + k] - (row == 9 ? frame[9 + k] : 0.0f);
            }
            for (int axis = 0; axis < 3; ++axis) {
                const float* v = frame.data() + 3 * axis;
                const float d = (delta[0] * v[0] + delta[1] * v[1] + delta[2] * v[2]) * factors[axis];
                for (int k = 0; k < 3; ++k) part[row + k] += d * v[k];
            }
        }
        return std::all_of(part.begin(), part.end(), [](float v) { return std::isfinite(v); });
    }
};

void DrawCarModel(X86Context& ctx, uint8_t* base);

}  // namespace vehicle
}  // namespace game::mods
