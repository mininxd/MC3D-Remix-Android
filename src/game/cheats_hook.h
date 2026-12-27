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
bool ShouldSkipOnlineRemoteGlowDraw();
// True while a player or racer vehicle body pass is being submitted. The Vulkan
// backend uses this to keep car paint out of the reduced-resolution bloom target.
bool IsCarBodyBloomPass();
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
                       float top_y, float bot_y, float& out_y);

bool IsNativeReplayPlaybackActive();

}  // namespace game::cheats
