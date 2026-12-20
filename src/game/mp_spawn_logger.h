#pragma once
// Single-shot multiplayer race-start car XYZ spawn logger for object_logs.txt.
// Captures own car + every remote/online racer slot position (inst, ics, col_inst) strictly
// at race start (LOAD_RELEASE and COUNTDOWN_START) so ground-sinking bugs can be diagnosed.

#include <cstdint>

namespace game {
namespace mp_spawn_log {

enum class Stage : uint8_t {
    LoadRelease = 0,
    CountdownStart = 1,
};

struct CarSnapshot {
    const char* role = "REMOTE";   // "LOCAL" or "REMOTE" or "SLOT"
    uint32_t player_id = 0u;
    int slot_idx = -1;
    uint32_t veh_va = 0u;
    uint32_t racer_va = 0u;
    const char* nickname = "";
    const char* model = "";
};

// Resets single-shot latches once the client leaves an online race session.
void ResetIfIdle(bool in_online_race, uint32_t session_gen);

// Logs own car + all supplied online car snapshots once per (session_gen, stage) into object_logs.txt
// with WARN severity so entries persist under WARN/ERROR-only object_logs filtering.
void LogRaceStartCars(Stage stage,
                      uint16_t race_id,
                      uint32_t session_gen,
                      int local_grid_slot,
                      uint32_t race_state,
                      uint32_t local_veh_va,
                      const char* local_model,
                      const CarSnapshot* remotes,
                      uint32_t remote_count);

}  // namespace mp_spawn_log
}  // namespace game
