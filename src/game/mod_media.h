#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

struct lua_State;

namespace game::mods::media {

struct Texture;
std::shared_ptr<Texture> LoadCarTexture(const std::filesystem::path& path);
uint32_t UploadTexture(const std::shared_ptr<Texture>& texture);

// First argument is a relative file name and upvalue 1 is the owning mod directory.
std::filesystem::path Asset(lua_State* L, const char* suffix);
void Register(lua_State* L, const std::string& dir);
bool ReplaceActor(const char* dir, int64_t model, float frame, const float matrix[12], uint32_t drawable, uint32_t actor, float from, float blend);
bool Replaced(uint32_t drawable);
void RiderAnchor(const char* owner, const float matrix[12], uint32_t car, float clearance);
void RiderRenderPose(uint32_t car, const float matrix[12]);
bool HideRider(uint32_t car);
bool Project(float right, float up, float depth, float zoom, float& x, float& y);
bool Engine(const char* dir, uint32_t vehicle, int64_t sample, float gain, float rate, float pan, bool one_shot = false);
void CancelCruise();
void KeepPausedFrame(const std::string& dir);
void BeginTick();
void EndTick();
void Render();
void MixInto(float* out, uint32_t frames, uint32_t channels);
void Clear();

}  // namespace game::mods::media
