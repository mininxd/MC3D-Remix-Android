#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct X86Context;
namespace game::mods::media { struct Texture; }

namespace game::mods::cars {

struct Wheel {
    uint32_t mesh = 0;
    float x = 0, y = 0, z = 0, radius = 0;
    bool steer = false;
    std::string groups;
};

struct Attachment {
    uint32_t mesh = 0;
    float x = 0, y = 0, z = 0;
    std::string groups;
};

struct RiderAnimation {
    float lean = 0;
    float turn = 0;
    float tuck = 0;
    float brake = 0;
};

struct VehicleDetail {
    std::string id;
    std::string state = "always";
    Attachment part;
    float emission = 0;
};

struct VehicleComponent {
    std::string id, obj, axes = "x y z", state = "always";
    float units = 1, x = 0, y = 0, z = 0;
    float yaw = 0, pitch = 0, roll = 0, scale = 1, emission = 0;
    std::array<float, 3> color{1, 1, 1};
    bool has_color = false, enabled = false;
    uint32_t mesh = 0;
};

struct ExhaustFlame {
    float x = 0, y = 0, z = 0;
    float dx = 0, dy = 0, dz = 1;
};

struct BloomConfig {
    bool active = false;
    float power = 1.0f;      // 0 disables bloom completely for this car (0..4)
    float threshold = 0.70f; // brightness cutoff above which the car blooms (0..1)
    float intensity = 1.0f;  // bloom strength multiplier (0..4)
};

struct AppearanceOption {
    std::string category, id, name, groups, material_name, texture;
    std::shared_ptr<media::Texture> image;
    std::vector<uint32_t> meshes;
    int price = 0;
    int bottles = 0;
    bool stock = false;
    int material = -1;
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    bool has_color = false;
};

struct AppearanceState {
    std::array<float, 3> primary{1.0f, 1.0f, 1.0f};
    std::array<float, 3> secondary{1.0f, 1.0f, 1.0f};
    std::array<float, 3> tertiary{1.0f, 1.0f, 1.0f};
    bool has_primary = false;
    bool has_secondary = false;
    bool has_tertiary = false;
    int nos = 0;
    std::map<std::string, std::string> selections;
};

struct AppearanceChoice {
    std::string category, id, name;
    int price, bottles;
    bool stock, installed;
};

struct BaseTexture {
    std::string material_name, texture;
    int material = -1;
    std::shared_ptr<media::Texture> image;
};

struct GarageStatus {
    std::string id, name, physics;
    uint32_t vehicle_id = 0, type = 0, slot = 0;
    bool selected = false;
    const char* status = "pending";
};

constexpr size_t kMaxExhaustFlames = 8;

struct VehicleDef {
    std::string owner, id, name, physics;
    std::string obj, axes, paint_name;
    float units = 1;
    uint32_t type = 0;
    uint32_t body_mesh = 0;
    int paint_material = -1;
    bool appearance_enabled = false, allow_nos = false;
    std::string secondary_name, tertiary_name;
    int secondary_material = -1;
    int tertiary_material = -1;
    std::vector<BaseTexture> base_textures;
    std::vector<AppearanceOption> appearance_options;
    float offset_y = 0;
    std::vector<Wheel> wheels;
    bool has_rider = false;
    Attachment rider;
    RiderAnimation rider_animation;
    std::vector<VehicleDetail> details;
    bool has_nitro_flames = false;
    std::vector<ExhaustFlame> nitro_flames;
    BloomConfig bloom;
    uint32_t tag = 0;
};

bool Register(VehicleDef def, const std::string& dir, std::string& error, uint32_t& number);
bool GetGarageStatus(const std::string& owner, const std::string& vehicle_id, GarageStatus& out);
bool SetComponent(const std::string& owner, const std::string& vehicle_id,
                  VehicleComponent component, std::string& error);
bool RemoveComponent(const std::string& owner, const std::string& vehicle_id, const std::string& id);
bool SetDetail(const std::string& owner, const std::string& vehicle_id,
               const std::string& detail_id, bool enabled);
bool SetDetailPosition(const std::string& owner, const std::string& vehicle_id,
                       const std::string& detail_id, float x, float y, float z);
bool SetExhaustPosition(const std::string& owner, const std::string& vehicle_id,
                        float x, float y, float z);
bool SetNitroFlamePosition(const std::string& owner, const std::string& vehicle_id,
                           float x, float y, float z, float dx = 0, float dy = 0, float dz = 1);
bool SetNitroFlamePositions(const std::string& owner, const std::string& vehicle_id,
                            std::vector<ExhaustFlame> flames);
bool ResetNitroFlames(const std::string& owner, const std::string& vehicle_id);
bool SetBloom(const std::string& owner, const std::string& vehicle_id, BloomConfig bloom);
bool GetBloom(const std::string& owner, const std::string& vehicle_id, BloomConfig& out);
bool ResetBloom(const std::string& owner, const std::string& vehicle_id);
bool SetAppearance(const std::string& owner, const std::string& vehicle_id,
                   AppearanceState appearance);
bool GetAppearance(const std::string& owner, const std::string& vehicle_id,
                   AppearanceState& out);
bool GetAppearanceOptions(const std::string& owner, const std::string& vehicle_id,
                          std::vector<AppearanceChoice>& out);
bool ResetAppearance(const std::string& owner, const std::string& vehicle_id);
int InstalledNos(uint32_t nitro);
int CurrentVehicleId();
int CurrentVehicleClass();
void Clear();
void FinishLoad();
bool UsesMesh(uint32_t id);
void RemoveOwner(const std::string& owner);
bool HasVehicles();
bool IsRegisteredCar(uint32_t data);
bool IgnoreOwnershipComparison(uint32_t name);
uint32_t GarageData(uint32_t garage);
void SyncGarage(const X86Context& ctx, uint8_t* base);
bool Draw(const X86Context& ctx, uint8_t* base);
bool UpdateExhaustFlames(X86Context& ctx, uint8_t* base);

}  // namespace game::mods::cars
