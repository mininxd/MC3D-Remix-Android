#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace game::mods::world {

struct ObjVertex {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b, a;
    float sr, sg, sb, shininess;
};

struct ObjMeshData {
    uint32_t id = 0u;
    std::vector<ObjVertex> vertices;
    float radius = 1.0f;
};

struct MeshInstance {
    uint32_t id = 0u;
    uint32_t mesh_id = 0u;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float scale = 1.0f;
    float yaw = 0.0f;
    float spin_speed = 1.8f;
    float bob_amp = 0.14f;
    int32_t city_id = -1;  // -1 = any city, 0..3 = specific city
    bool visible = true;
};

bool LoadObj(const std::string& obj_path, uint32_t& out_mesh_id);
bool SpawnMesh(uint32_t mesh_id, float x, float y, float z, float scale,
               float spin_speed, float bob_amp, int32_t city_id, uint32_t& out_inst_id);
bool SetMeshPos(uint32_t inst_id, float x, float y, float z);
bool SetMeshVisible(uint32_t inst_id, bool visible);
bool RemoveMesh(uint32_t inst_id);
void ClearAll();

bool HasVisibleInstances();
void SnapshotRenderData(std::vector<MeshInstance>& out_instances,
                        std::vector<std::shared_ptr<const ObjMeshData>>& out_meshes);

void SetCameraMatrices(const float view[16], const float proj[16]);
bool GetCameraMatrices(float out_view[16], float out_proj[16]);

void SetBikeNosBonus(int32_t bonus);
int32_t BikeNosBonus();

}  // namespace game::mods::world
