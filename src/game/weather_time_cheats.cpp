#include "game/weather_time_cheats.h"

#include <atomic>
#include <cstddef>

#include "core/log.h"
#include "game/guest_mem_safe.h"
#include "kernel/kernel.h"

namespace game::weather_time_cheats {
namespace {

constexpr uint32_t kNativeTimeGlobalAddr = 0x004B36BCu;
constexpr uint32_t kNativeWeatherGlobalAddr = 0x004B36C0u;
constexpr uint32_t kRaceSettingsPtrAddrs[] = {0x0053F2E0u, 0x0053F2E4u, 0x0053F2E8u};
constexpr uint32_t kOffValue = 0xFFFFFFFFu;

struct OptionChoice {
    uint32_t hw_val;
    const char* label;
};

// Order matches requested selection: Weather (Clear, Fog, Rain), Time (Midnight, Dusk, Dawn).
constexpr OptionChoice kWeatherChoices[] = {
    {kOffValue, "Off"},
    {0u, "Clear"},
    {1u, "Fog"},
    {2u, "Rain"},
};

constexpr OptionChoice kTimeChoices[] = {
    {kOffValue, "Off"},
    {1u, "Midnight"},
    {2u, "Dusk"},
    {0u, "Dawn"},
};

std::atomic<int> g_weather_idx{0};
std::atomic<int> g_time_idx{0};

void WriteOverride(uint32_t global_addr, uint32_t race_offset, uint32_t hw_val) {
    if (safe_mem::CanAccess(global_addr, 4u)) {
        kernel::W32(global_addr, hw_val);
    }
    if (hw_val == kOffValue) return;
    for (const uint32_t ptr_va : kRaceSettingsPtrAddrs) {
        const uint32_t rs = safe_mem::Read32(ptr_va, 0u);
        if (rs && safe_mem::CanAccess(rs + race_offset, 4u)) {
            kernel::W32(rs + race_offset, hw_val);
        }
    }
}

template <size_t N>
const char* StepChoice(std::atomic<int>& state_idx, const OptionChoice (&choices)[N],
                       uint32_t global_addr, uint32_t race_offset, int step) {
    const int n = static_cast<int>(N);
    int idx = state_idx.load(std::memory_order_relaxed);
    if (idx < 0 || idx >= n) idx = 0;
    if (step != 0) {
        idx = ((idx + step) % n + n) % n;
        state_idx.store(idx, std::memory_order_relaxed);
        WriteOverride(global_addr, race_offset, choices[idx].hw_val);
    }
    return choices[idx].label;
}

}  // namespace

CheatKind MatchCheatCode(const std::string& upper_trimmed_code) {
    if (upper_trimmed_code == "SKYCONTROL") return CheatKind::WeatherPack;
    if (upper_trimmed_code == "CLOCKWORK") return CheatKind::TimePack;
    return CheatKind::None;
}

void ActivateCheatCode(CheatKind kind) {
    if (kind == CheatKind::WeatherPack) {
        const char* label = StepChoice(g_weather_idx, kWeatherChoices, kNativeWeatherGlobalAddr, 0x08u, 1);
        LOGI("[OK] cheats: SKYCONTROL -> Weather: %s", label);
    } else if (kind == CheatKind::TimePack) {
        const char* label = StepChoice(g_time_idx, kTimeChoices, kNativeTimeGlobalAddr, 0x04u, 1);
        LOGI("[OK] cheats: CLOCKWORK -> Time: %s", label);
    }
}

void ResetSessionState() {
    g_weather_idx.store(0, std::memory_order_relaxed);
    g_time_idx.store(0, std::memory_order_relaxed);
    WriteOverride(kNativeWeatherGlobalAddr, 0x08u, kOffValue);
    WriteOverride(kNativeTimeGlobalAddr, 0x04u, kOffValue);
}

void SyncActiveOverrides() {
    const int w_idx = g_weather_idx.load(std::memory_order_relaxed);
    if (w_idx > 0 && w_idx < static_cast<int>(sizeof(kWeatherChoices) / sizeof(kWeatherChoices[0]))) {
        WriteOverride(kNativeWeatherGlobalAddr, 0x08u, kWeatherChoices[w_idx].hw_val);
    }
    const int t_idx = g_time_idx.load(std::memory_order_relaxed);
    if (t_idx > 0 && t_idx < static_cast<int>(sizeof(kTimeChoices) / sizeof(kTimeChoices[0]))) {
        WriteOverride(kNativeTimeGlobalAddr, 0x04u, kTimeChoices[t_idx].hw_val);
    }
}

bool IsCollectionRow(int row_id) {
    return row_id >= kRowIdBase && row_id < kRowIdEnd;
}

void AppendCollectionRows(std::vector<app::rows::Row>& out, bool weather_collected, bool time_collected) {
    if (weather_collected) {
        out.push_back({app::rows::Kind::Value, kRowWeather, "Weather"});
    }
    if (time_collected) {
        out.push_back({app::rows::Kind::Value, kRowTime, "Time of Day"});
    }
}

std::string StepCollectionRow(int row_id, int step) {
    if (row_id == kRowWeather) {
        return StepChoice(g_weather_idx, kWeatherChoices, kNativeWeatherGlobalAddr, 0x08u, step);
    }
    if (row_id == kRowTime) {
        return StepChoice(g_time_idx, kTimeChoices, kNativeTimeGlobalAddr, 0x04u, step);
    }
    return "";
}

}  // namespace game::weather_time_cheats
