#pragma once

#include <cstdint>
#include <string>

struct lua_State;

namespace game::mods::media {

void Register(lua_State* L, const std::string& dir);
void BeginTick();
void EndTick();
void Render();
void MixInto(float* out, uint32_t frames, uint32_t channels);
void Clear();

}  // namespace game::mods::media
