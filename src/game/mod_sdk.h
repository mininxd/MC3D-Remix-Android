#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace game::mods {

struct ModInfo {
    std::string folder;
    std::string path;
    std::string mod_name;
    std::string description;
    std::string author;
    std::string version;
    std::string entry = "main.lua";
    std::string icon_path;
    int load_order = 100;
    bool enabled = true;
    bool entry_declared = false;
    bool has_script = false;
    bool script_loaded = false;
    bool has_car_tweaks = false;
    uint32_t override_count = 0;
    uint32_t menu_button_count = 0;
};

struct CarTweaksState {
    bool active = false;
    float special_recharge_mult = 1.0f;
    float ai_ratio_mult = 1.0f;
    float rubberband_mult = 1.0f;
};

struct BloomOverride {
    bool active = false;
    float power = 1.0f;          // 0 = disabled, 0..4 multiplier
    bool has_threshold = false;
    float threshold = 0.70f;     // 0..1 extract threshold (volumetric haze/bloom)
    float intensity = 1.0f;      // 0..4 multiplier
};

// Initializes mc3dr/mods/, scans installed mods, indexes override/, and executes enabled Lua scripts.
void Init();
void Reload();

std::string ModsDir();
std::string GetModsJson();
bool SetModEnabled(const std::string& folder, bool enabled);
void MarkPendingRestart();
bool PendingRestart();

// Dynamic Main Menu buttons registered by Lua mods via mc3.menu.add_button(label, callback).
std::vector<std::string> GetMainMenuButtonLabels();
void TriggerMainMenuButton(size_t index);

// Lifecycle events delivered to Lua callbacks registered with mc3.on(event, fn).
// Supported events: "init", "main_menu", "tick", "race_start".
bool HasEventListeners(const char* event_name);
void FireEvent(const char* event_name);

// Called by mod_lua when a script updates car/difficulty tweaks via mc3.car.*.
void ApplyScriptCarTweaks(float special_mult, float ai_ratio_mult, float rubberband_mult, bool active);

// Runtime bloom override controlled by Lua mods via mc3.world.set_bloom / reset_bloom.
void SetBloomOverride(const BloomOverride& cfg);
void ResetBloomOverride();
BloomOverride GetBloomOverride();

// Fast asset override lookup for src/kernel/files.cpp Resolve().
std::string ResolveAssetOverride(const std::vector<std::string>& parts);
// Registers or updates a virtual override path (e.g. "__mc3dr_mesh/foo.mesh" -> "/data/.../foo.mesh").
void RegisterRuntimeOverride(const std::string& rel_path, const std::string& host_path);

// Global car/difficulty multipliers aggregated across active Lua mods (1.0 when none active).
bool HasCarTweaks();
float SpecialRechargeMult();
float AiRatioMult();
float RubberbandMult();

}  // namespace game::mods
