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
void ApplyBikeNosBonusToCurrentPlayer();

struct AirState {
    uint32_t vehicle_id = 0;
    bool airborne = false;
    float dt = 0.0f;
    float up_y = 0.0f;
    float rotation[3]{};
    bool nitro_active = false;
};
bool GetPlayerAirState(AirState& state);
bool SpinAirborne(X86Context& ctx, uint8_t* base, float degrees_per_second);
int AddPlayerNos(int count);
void BeginAirRotationTick();
bool SetAirRotationScale(float scale);
bool TryRewardBoost(X86Context& ctx, uint8_t* base);

}  // namespace game::cheats
