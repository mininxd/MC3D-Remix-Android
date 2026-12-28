#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct X86Context;

namespace game::mods::hud {

// gfxFont::Draw tests right (0xEB813), then center (0xEB824).
enum class Position : uint32_t { Left = 0, Center = 1, Right = 4 };

struct Line {
    Position position;
    float y, scale;
    uint32_t argb;
    std::string text;
};

void ShowNativeBanner(const std::string& title, const std::string& subtitle,
                      float duration_sec, uint32_t title_argb, uint32_t sub_argb,
                      Position position = Position::Center);
void Clear();
std::vector<Line> ActiveLines(uint64_t now_ms);

// Triggers MC3's authentic hudSplashManager Slot 0x1D (splash_collectable).
// If custom_text is empty and total > 0, formats via MC3's localized "splash_collected %d of %d".
bool TriggerCollectibleSplash(X86Context& ctx, uint8_t* base,
                              int32_t count, int32_t total,
                              const std::string& custom_text);

// Triggers MC3's authentic hudSplashManager Slot 0x18 (splash_music) with the current track title.
bool TriggerMusicSplash(X86Context& ctx, uint8_t* base, const std::string& track_text);

}  // namespace game::mods::hud
