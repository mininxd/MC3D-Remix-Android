#pragma once

#include <cmath>
#include <cstdint>

namespace game::city_detail {

// The PVS builds rows from a diameter in cells, minus one. Keep at least
// three rows around the player, and never increase a short stock radius.
inline float Radius(uint32_t mode, float radius, float cell) {
    if ((mode != 2 && mode != 3) || !std::isfinite(radius) || !std::isfinite(cell) ||
        cell <= 0 || radius <= 2 * cell) return radius;
    const float scaled = radius * (mode == 2 ? 0.8f : 0.6f);
    return scaled < 2 * cell ? 2 * cell : scaled;
}

inline thread_local uint8_t draw_mode = 1;

struct DrawScope {
    const uint8_t previous = draw_mode;
    explicit DrawScope(uint8_t mode) { draw_mode = mode; }
    ~DrawScope() { draw_mode = previous; }
};

// Use the nearest projected corner so a long facade reaching the camera
// keeps full detail. Orthographic and near-plane crossings stay unchanged.
inline uint32_t MipSteps(uint32_t mode, float nearest_w, float coverage) {
    if ((mode != 2 && mode != 3) || !std::isfinite(nearest_w) || !std::isfinite(coverage) ||
        coverage <= 0 || coverage > 0.40f) return 0;
    if (mode == 3 && nearest_w >= 165.f) return 2;
    return nearest_w >= (mode == 2 ? 130.f : 85.f) ? 1 : 0;
}

}  // namespace game::city_detail
