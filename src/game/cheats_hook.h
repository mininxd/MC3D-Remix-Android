#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/menu.h"

struct X86Context;
namespace input {
struct Pad;
}

namespace game::cheats {

void OnFrameTick();
void SyncPromptVisibility(X86Context& ctx, uint8_t* base);

bool IsCollectionRow(int row_id);
const app::rows::Row* CollectionRows(size_t* count);
std::string FormatCollectionRowValue(int row_id, int step);
bool BetaFeaturesActive();
void SyncPersistedBetaCheat();
bool IsOnlineCruiseActive();
bool IsZeroCostActive();
bool ShouldSkipOnlineRemoteGlowDraw();
void NoteCityMapRendered();
std::string ActiveSaveName();
std::string EffectiveOnlineNickname();
bool HasGameplayCheatsActive();
bool IsPublicRoomName(const std::string& raw);
std::string EffectiveOnlineRoom();
void DrawNativeHudQuickChat(X86Context& ctx, uint8_t* base);
void ProcessGamepadQuickChat(input::Pad& pad);
bool IsGamepadQuickChatOpen();
bool IsGamepadQuickChatEligible();

bool ProbeWorldGroundY(X86Context& ctx, uint8_t* base, float x, float z,
                       float top_y, float bot_y, float& out_y, uint32_t exclude = 0);
float ReadVehInstRestClearance(uint32_t sim, uint32_t collider);

bool CastStaticWorldRay(X86Context& ctx, uint8_t* base, float ax, float ay, float az,
                        float bx, float by, float bz, float hit[3], float normal[3]);
bool CastModWorldRay(X86Context& ctx, uint8_t* base, float ax, float ay, float az,
                     float bx, float by, float bz, float hit[3], uint32_t exclude, float normal[3] = nullptr);
void PlaceModVehicle(X86Context& ctx, uint8_t* base, uint32_t car, uint32_t instance,
                     float matrix[12], bool ground);
void SyncModTraffic(X86Context& ctx, uint8_t* base, uint32_t ambient,
                    const float matrix[12], float speed, float dt);

bool IsNativeReplayPlaybackActive();

}  // namespace game::cheats
