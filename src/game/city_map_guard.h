#pragma once
// Modular Full City Map 3D-world traversal/pass skip guard.
// Skips expensive CPU PVS, lighting prep, 18-system city render loop, and racer pre/post draw passes
// while Telemetry().in_city_map is true and no ScopedCityMapDraw is active.

#include <cstdint>

namespace game {
namespace city_map_guard {

uint64_t SkippedPassCount();
void NoteSkippedPass();
void ResetSkipCount();

}  // namespace city_map_guard
}  // namespace game
