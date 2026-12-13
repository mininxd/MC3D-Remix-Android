#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common/menu.h"

namespace game::weather_time_cheats {

inline constexpr int kRowIdBase = 1100;
inline constexpr int kRowWeather = kRowIdBase + 0;
inline constexpr int kRowTime = kRowIdBase + 1;
inline constexpr int kRowIdEnd = kRowIdBase + 2;

enum class CheatKind : int {
    None = 0,
    WeatherPack = 1,  // SKYCONTROL: Off / Clear / Fog / Rain
    TimePack = 2,     // CLOCKWORK: Off / Midnight / Dusk / Dawn
};

// Matches a cheat entry string (case-insensitive, trimmed). Returns CheatKind::None if unmatched.
CheatKind MatchCheatCode(const std::string& upper_trimmed_code);

// Applies/cycles the cheat when entered in MC3's Cheat Codes screen.
void ActivateCheatCode(CheatKind kind);

// Resets active overrides to Off (0xFFFFFFFF) on save unload/switch.
void ResetSessionState();

// Keeps MC3 globals (0x004B36C0 / 0x004B36BC) and RaceSettings pointers synced while active.
void SyncActiveOverrides();

// Cheat Collections integration.
bool IsCollectionRow(int row_id);
void AppendCollectionRows(std::vector<app::rows::Row>& out, bool weather_collected, bool time_collected);
std::string StepCollectionRow(int row_id, int step);

}  // namespace game::weather_time_cheats
