#pragma once

#include <cmath>
#include <cstdint>
#include <unordered_set>

#include "game/guest_mem_safe.h"

namespace game::train_audio {

// The listener list is rebuilt each frame by sub_00219200. The normal sound
// fallback at zero listeners uses the world origin, which can be near a track.
inline bool InRange(uint32_t body, uint32_t sound) {
    using namespace safe_mem;
    const auto count = Read32(0x5364cc);
    if (!count || count > 4 || !CanAccess(body, 0x40)) return false;
    const float outer = ReadF32(sound + 0x58);
    if (!std::isfinite(outer) || outer <= 0) return false;
    const float up = ReadF32(body + 0x20);
    if (!(up > 0 && up <= 1.01f)) return false;
    const float x = ReadF32(body + 0x34), y = ReadF32(body + 0x38), z = ReadF32(body + 0x3c);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t listener = 0x536508 + i * 0x7c;
        const float dx = x - ReadF32(listener);
        const float dy = y - ReadF32(listener + 4);
        const float dz = z - ReadF32(listener + 8);
        if (dx*dx + dy*dy + dz*dz < outer*outer) return true;
    }
    return false;
}

struct Passes {
    std::unordered_set<uint32_t> horns;

    template<class Update, class Stop>
    void Segment(uint32_t segment, Update update, Stop stop) {
        using namespace safe_mem;
        const auto settings = Read32(0x53f2e0);
        if (!settings || Read32(settings) != 3 || !CanAccess(segment, 0x74)) {
            update();
            return;
        }
        const auto body = Read32(segment + 0x24);
        const auto loop = Read32(segment + 0x2c);
        const auto horn = Read32(segment + 0x30);
        auto suppress = [&](uint32_t sound, bool one_shot) {
            if (!sound || !CanAccess(sound, 0x74) || Read32(sound) != 0x46e168) return false;
            if (!InRange(body, sound)) {
                if (one_shot) horns.erase(sound);
                if (Read32(sound + 0x0c)) stop(sound);
                return true;
            }
            // Both sounds retry on +6C, even though only TRAIN_LP is a loop.
            // Let a playing horn keep receiving positions until it finishes.
            return one_shot && Read8(sound + 0x6c) && horns.count(sound);
        };
        const bool skip_loop = suppress(loop, false);
        const bool skip_horn = suppress(horn, true);
        // These two optional slots are read only by the audio tail of the
        // segment update. Leave physics, visibility and the cue owners intact.
        if (skip_loop) kernel::W32(segment + 0x2c, 0);
        if (skip_horn) kernel::W32(segment + 0x30, 0);
        update();
        if (skip_loop) kernel::W32(segment + 0x2c, loop);
        if (skip_horn) kernel::W32(segment + 0x30, horn);
        else if (horn && Read32(horn + 0x0c)) horns.insert(horn);
    }
};

}  // namespace game::train_audio
