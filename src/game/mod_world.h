#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "game/mod_scale.h"
#include "game/mod_cars.h"

struct X86Context;

namespace game {
namespace mods {
namespace world {

// Loads a native MC3 .mesh file (ASCII version 1.10 or binary version 2.00/2.1x)
// or converts a Wavefront .obj (+ .mtl) into an MC3 .mesh under a local cache and registers it.
bool LoadMesh(const std::string& path, uint32_t& out_mesh_id, const std::string& mod_dir = {});

// Compatibility alias for LoadMesh (auto-converts .obj + .mtl to native MC3 .mesh).
bool LoadObj(const std::string& obj_path, uint32_t& out_mesh_id);

struct CarPart {
    struct MaterialOverride {
        int material = -1;
        std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    };
    struct TextureOverride {
        int material;
        std::shared_ptr<media::Texture> image;
        bool vinyl;
    };
    uint32_t mesh_id = 0;
    Matrix34 matrix{};
    int paint_material = -1;
    std::array<float, 3> paint{};
    std::vector<MaterialOverride> material_overrides;
    std::vector<TextureOverride> textures;
    float emission = -1;
    cars::BloomConfig bloom;
    bool has_color = false;
    std::array<float, 3> color{1, 1, 1};
};

struct MeshGroundPoint {
    float x = 0;
    float y = 0;
    float z = 0;
};

bool LoadCarObj(cars::VehicleDef& def, const std::string& dir, std::string& error,
                std::vector<uint32_t>& loaded_parts);
void DiscardCarObj(const std::vector<uint32_t>& loaded_parts);
bool DrawObjParts(const std::vector<CarPart>& parts, bool shared_materials);
bool ValidCarMesh(uint32_t mesh_id, const std::string& mod_dir, int material = -1);
bool GetMeshGroundPoint(uint32_t mesh_id, MeshGroundPoint& out);
bool DrawCarParts(const X86Context& caller, uint8_t* base, const std::vector<CarPart>& parts);

// Spawns an instance of a loaded mesh in the 3D game world.
// city_id: 0=San Diego, 1=Atlanta, 2=Detroit, 3=Tokyo, -1=all cities.
bool SpawnMesh(uint32_t mesh_id, float x, float y, float z,
               float scale, float spin_deg_per_sec, float bob_amp,
               int32_t city_id, uint32_t& out_inst_id);
bool SpawnMeshScaled(uint32_t mesh_id, float x, float y, float z,
                     float scale_x, float scale_y, float scale_z,
                     float spin_deg_per_sec, float bob_amp,
                     int32_t city_id, uint32_t& out_inst_id);

bool SetMeshPos(uint32_t inst_id, float x, float y, float z);
bool SetMeshScale(uint32_t inst_id, float scale_x, float scale_y, float scale_z);
bool SetMeshVisible(uint32_t inst_id, bool visible);
bool RemoveMesh(uint32_t inst_id);
void ClearAll(bool preserve_cars = false);

bool HasVisibleInstances();

// Spawns MC3's native collectible pickup particle burst (sub_00036F60, 500 particles) at (x, y, z).
bool SpawnCollectibleParticles(X86Context& ctx, uint8_t* base,
                               float x, float y, float z, float ground_y);

// Renders all visible mod instances using MC3's native modModel / modShader pipeline.
// Called on the guest render thread inside sub_0021E110.
void RenderNativeModMeshes(X86Context& ctx, uint8_t* base);

}  // namespace world
}  // namespace mods
}  // namespace game
