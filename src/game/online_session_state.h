#pragma once
// Modular Online Session State Machine:
// Classifies MC3's live gameplay context (Career Cruise vs Career Race vs Garage vs Arcade vs Cutscene/Menu)
// so players entering Career Races, Garages, Arcade events, or Cutscenes cleanly leave public Cruise
// and never leak/ghost into Career Cruise sessions.

#include <cstdint>

namespace game {
namespace online_session {

enum class Activity : uint8_t {
    Offline = 0,
    MenuOrLoading,
    Garage,
    CareerCruise,
    CareerRace,
    ArcadeMode,
    ReplayOrCutscene,
};

struct StateSnapshot {
    Activity activity = Activity::Offline;
    bool allow_cruise_sync = false;
    bool exited_garage = false;
    uint32_t game_mode = 0u;
    uint32_t app_state = 0u;
    uint32_t event_type = 0xFFFFFFFFu;
    uint32_t race_state = 0u;
    uint32_t city_id = 0u;
};

const char* ActivityName(Activity a);

// Evaluates current MC3 guest memory + UI telemetry and logs activity transitions into object_logs.txt.
StateSnapshot Evaluate(uint32_t veh_phys_va, bool has_car, uint32_t city_id);

}  // namespace online_session
}  // namespace game
