#pragma once

#include <algorithm>
#include <cstdint>

namespace game::difficulty {

inline constexpr uint32_t kEasy = 0u;
inline constexpr uint32_t kNormal = 1u;
inline constexpr uint32_t kHard = 2u;
inline constexpr uint32_t kHardcore = 3u;
inline constexpr uint32_t kDumbAi = 4u;

inline float SpecialRechargeDeltaFactor(uint32_t diff) {
    switch (diff) {
        case kEasy:
        case kDumbAi: return 0.25f;    // 1.25x recharge rate
        case kHard: return -0.20f;     // 0.80x recharge rate
        case kHardcore: return -0.25f; // 0.75x recharge rate
        default: return 0.0f;          // 1.00x stock
    }
}

inline float ScaleRatio(uint32_t diff, float ratio) {
    if (diff == kEasy || diff == kDumbAi) {
        float easy_ratio = (ratio > 1.0f) ? (1.0f + (ratio - 1.0f) * 0.40f) : ratio;
        easy_ratio = std::max(0.50f, easy_ratio * 0.90f);
        if (diff == kDumbAi) {
            return std::max(0.25f, easy_ratio * 0.50f);
        }
        return easy_ratio;
    }
    if (diff == kHard) return std::clamp(ratio * 1.15f, 0.50f, 2.50f);
    if (diff == kHardcore) return std::clamp(ratio * 1.50f, 0.50f, 3.00f);
    return ratio;
}

inline float ScaleEscalationStep(uint32_t diff, float orig_inc) {
    switch (diff) {
        case kDumbAi: return orig_inc * 0.275f;
        case kEasy: return orig_inc * 0.55f;
        case kHard: return orig_inc * 1.15f;
        case kHardcore: return orig_inc * 1.25f;
        default: return orig_inc;
    }
}

inline float ScaleEscalationCap(uint32_t diff, float orig_hi) {
    switch (diff) {
        case kDumbAi: return std::min(orig_hi, 0.275f);
        case kEasy: return std::min(orig_hi, 0.55f);
        case kHard: return std::min(1.0f, orig_hi * 1.15f);
        case kHardcore: return std::min(1.0f, orig_hi * 1.25f);
        default: return orig_hi;
    }
}

inline float ScaleRubberband(uint32_t diff, float orig_rb) {
    float scale = 1.0f;
    switch (diff) {
        case kDumbAi: scale = 0.425f; break;
        case kEasy: scale = 0.85f; break;
        case kHard: scale = 1.15f; break;
        case kHardcore: scale = 1.25f; break;
        default: return orig_rb;
    }
    return std::clamp(orig_rb * scale, 0.0f, 1.0f);
}

}  // namespace game::difficulty
