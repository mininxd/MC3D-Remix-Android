#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

struct lua_State;

namespace game::mods::media {

// First argument is a relative file name and upvalue 1 is the owning mod directory.
std::filesystem::path Asset(lua_State* L, const char* suffix);
void Register(lua_State* L, const std::string& dir);
void BeginTick();
void EndTick();
void Render();
void MixInto(float* out, uint32_t frames, uint32_t channels);
void Clear();

}  // namespace game::mods::media
