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
constexpr uint8_t kBloomFlagCarBody = 1u;
constexpr uint8_t kBloomFlagInBloomPass = 2u;
inline thread_local uint8_t g_bloom_draw_flags = 0u;

struct BloomDrawFlagsScope {
    uint8_t prev;
    explicit BloomDrawFlagsScope(uint8_t flags) : prev(g_bloom_draw_flags) { g_bloom_draw_flags = flags; }
    ~BloomDrawFlagsScope() { g_bloom_draw_flags = prev; }
};

inline uint8_t CurrentBloomDrawFlags() { return g_bloom_draw_flags; }
// True while a player or racer vehicle body pass is being submitted. The Vulkan
// backend uses this to build a per-pixel mask that excludes car paint from bloom
// and volumetric post-processing.
inline bool IsCarBodyBloomPass() { return (g_bloom_draw_flags & kBloomFlagCarBody) != 0u; }
// True while mcFbGlow::RenderBloom (sub_00043520) is submitting its passes.
inline bool IsInBloomPass() { return (g_bloom_draw_flags & kBloomFlagInBloomPass) != 0u; }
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
