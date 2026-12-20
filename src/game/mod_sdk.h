#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace game::mods {

struct MainMenuButton {
    std::string mod_folder;
    std::string mod_name;
    std::string label;
    std::string title;
    std::string message;
};

struct CarTweaks {
    bool active = false;
    float special_recharge_mult = 1.0f;
    float ai_ratio_mult = 1.0f;
    float rubberband_mult = 1.0f;
};

struct ModInfo {
    std::string folder;
    std::string path;
    std::string mod_name;
    std::string description;
    std::string author;
    std::string version;
    int load_order = 100;
    bool enabled = true;
    uint32_t override_count = 0;
    std::vector<MainMenuButton> main_menu_buttons;
    CarTweaks car_tweaks{};
};

// Initializes mc3dr/mods/, seeds the sample "hello world" mod on first run (via .seeded marker),
// and scans installed mods. Safe to call multiple times.
void Init();
void Reload();

std::string ModsDir();
std::string GetModsJson();
bool SetModEnabled(const std::string& folder, bool enabled);
bool PendingRestart();

std::vector<MainMenuButton> GetMainMenuButtons();
void TriggerMainMenuButton(size_t index);

// Fast asset override lookup for src/kernel/files.cpp Resolve().
// Returns full host path when an enabled mod overrides the requested Xbox path parts.
std::string ResolveAssetOverride(const std::vector<std::string>& parts);

// Global car/difficulty multipliers aggregated across enabled mods (1.0 when none active).
bool HasCarTweaks();
float SpecialRechargeMult();
float AiRatioMult();
float RubberbandMult();

}  // namespace game::mods
