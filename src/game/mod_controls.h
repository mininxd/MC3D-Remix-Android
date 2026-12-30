#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct lua_State;
namespace input { struct Pad; }

namespace game::mods::controls {

constexpr int kIconSize = 128, kAtlasWidth = 2048, kIconRows = 2;
constexpr int kAtlasTop = 1536, kAtlasHeight = kAtlasTop + kIconSize * kIconRows;
constexpr int kMaxActions = 24;

struct Circle { float x, y, r; };
struct Action {
    std::string id;
    int pad = -1, icon = -1, nub = -1;
    uint16_t hold_ms = 0;
    bool camera = false, city_map = false;
    float x = 0, y = 0, radius = 0;
    int anchor = 0;
    bool stick = false, drag = false, gesture = false, continuous = false;
    Circle Bounds(float width, float height) const;
};
struct Layout {
    std::string owner, dir;
    bool exclusive = false;
    uint16_t reserved = 0;
    uint64_t revision = 0;
    std::vector<Action> actions;
};
using Profile = std::shared_ptr<const Layout>;
struct Value { bool down = false; float x = 0, y = 0; };
struct Indicator { int icon = -1, arrow = -1; float angle = 0; bool hidden = false, latched = false; };
Indicator GetIndicator(const Profile& p, size_t i);

void Register(lua_State* L, const std::string& folder, const std::string& dir);
void BeginTick();
void EndTick();
void Cancel(const std::string& folder);
void Clear();

Profile Active();
bool CapturePad(input::Pad& pad, bool gameplay, uint64_t now_ms);
void ResetInput();
int Hit(const Layout& layout, float x, float y, float width, float height);
void Touch(const Profile& profile, size_t index, bool down, float x = 0, float y = 0);
void Drag(const Profile& profile, float dx, float dy, int action = -1);
Value Feedback(const Profile& profile, size_t index);
uint64_t CopyIcons(uint64_t uploaded, std::vector<uint8_t>& pixels);

}  // namespace game::mods::controls
