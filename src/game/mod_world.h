#pragma once

#include <cstdint>
#include <string>

struct X86Context;

namespace game {
namespace mods {
namespace world {

// Loads a native MC3 .mesh file (ASCII version 1.10 or binary version 2.00/2.1x)
// or converts a Wavefront .obj (+ .mtl) into an MC3 .mesh under a local cache and registers it.
bool LoadMesh(const std::string& path, uint32_t& out_mesh_id);

// Compatibility alias for LoadMesh (auto-converts .obj + .mtl to native MC3 .mesh).
bool LoadObj(const std::string& obj_path, uint32_t& out_mesh_id);

// Spawns an instance of a loaded mesh in the 3D game world.
// city_id: 0=San Diego, 1=Atlanta, 2=Detroit, 3=Tokyo, -1=all cities.
bool SpawnMesh(uint32_t mesh_id, float x, float y, float z,
               float scale, float spin_deg_per_sec, float bob_amp,
               int32_t city_id, uint32_t& out_inst_id);

bool SetMeshPos(uint32_t inst_id, float x, float y, float z);
bool SetMeshVisible(uint32_t inst_id, bool visible);
bool RemoveMesh(uint32_t inst_id);
void ClearAll();

bool HasVisibleInstances();

// Bike nitro capacity bonus granted by mods (e.g. +1 Nitro reward).
void SetBikeNosBonus(int32_t bonus);
int32_t BikeNosBonus();

struct NativeBannerState {
    std::string title;
    std::string subtitle;
    uint32_t title_argb = 0xFFF6C84Cu;
    uint32_t sub_argb = 0xFFFFFFFFu;
    uint64_t start_ms = 0;
    uint64_t duration_ms = 0;
};

// Queues a Rockstar-style native MC3 HUD banner rendered via gfxFont inside gameplay HUD.
void ShowNativeBanner(const std::string& title, const std::string& subtitle,
                      float duration_sec, uint32_t title_argb, uint32_t sub_argb);
bool GetActiveNativeBanner(uint64_t now_ms, NativeBannerState& out_banner);

// Triggers MC3's authentic hudSplashManager Slot 0x1D (splash_collectable).
// If custom_text is empty and total > 0, formats via MC3's localized "splash_collected %d of %d".
bool TriggerCollectibleSplash(X86Context& ctx, uint8_t* base,
                              int32_t count, int32_t total,
                              const std::string& custom_text);

// Spawns MC3's native collectible pickup particle burst (sub_00036F60, 500 particles) at (x, y, z).
bool SpawnCollectibleParticles(X86Context& ctx, uint8_t* base,
                               float x, float y, float z, float ground_y);

// Renders all visible mod instances using MC3's native modModel / modShader pipeline.
// Called on the guest render thread inside sub_0021E110.
void RenderNativeModMeshes(X86Context& ctx, uint8_t* base);

}  // namespace world
}  // namespace mods
}  // namespace game
