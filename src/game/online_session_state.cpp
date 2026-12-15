#include "game/online_session_state.h"

#include "common/online_client.h"
#include "common/options.h"
#include "game/guest_mem_safe.h"
#include "game/object_logger.h"
#include "game/touch_context.h"

#include <atomic>

namespace game {
namespace online_session {

namespace {

constexpr uint32_t kGameModeAddr = 0x0053F2D4u;      // 0=Frontend, 1=Arcade, 2=Career
constexpr uint32_t kStateMgrPtrAddr = 0x00557ED0u;   // +0x04: 2=Driving, 3=Pause/Map, 7=Frontend
constexpr uint32_t kCityMgrPtrAddr = 0x00533E24u;    // +0x04 -> mcEventData* (+0x10: 1=Cruise, others=Race)
constexpr uint32_t kRaceTimerPtrAddr = 0x00557EECu;  // +0x04: race state machine

std::atomic<uint8_t> g_last_activity{static_cast<uint8_t>(Activity::Offline)};
std::atomic<uint32_t> g_saw_online_race_gen{0u};

}  // namespace

const char* ActivityName(Activity a) {
    switch (a) {
        case Activity::Offline: return "OFFLINE";
        case Activity::MenuOrLoading: return "MENU";
        case Activity::Garage: return "GARAGE";
        case Activity::CareerCruise: return "CAREER_CRUISE";
        case Activity::CareerRace: return "CAREER_RACE";
        case Activity::ArcadeMode: return "ARCADE";
        case Activity::ReplayOrCutscene: return "CUTSCENE";
        default: return "UNKNOWN";
    }
}

StateSnapshot Evaluate(uint32_t veh_phys_va, bool has_car, uint32_t city_id) {
    StateSnapshot st{};
    st.city_id = city_id;

    if (!game::Opt().online_mode) {
        st.activity = Activity::Offline;
        g_saw_online_race_gen.store(0u, std::memory_order_relaxed);
        online::SetOnlineRaceSession(false);
        g_last_activity.store(static_cast<uint8_t>(st.activity), std::memory_order_relaxed);
        return st;
    }

    st.game_mode = safe_mem::Read32(kGameModeAddr, 0u);
    const uint32_t state_mgr = safe_mem::Read32(kStateMgrPtrAddr, 0u);
    st.app_state = (state_mgr && safe_mem::CanAccess(state_mgr + 0x04u, 4u))
                       ? safe_mem::Read32(state_mgr + 0x04u, 0u)
                       : 0u;

    const uint32_t city_mgr = safe_mem::Read32(kCityMgrPtrAddr, 0u);
    const uint32_t cur_ev = (city_mgr && safe_mem::CanAccess(city_mgr + 0x04u, 4u))
                                ? safe_mem::Read32(city_mgr + 0x04u, 0u)
                                : 0u;
    if (cur_ev && safe_mem::CanAccess(cur_ev + 0x10u, 4u)) {
        st.event_type = safe_mem::Read32(cur_ev + 0x10u, 0xFFFFFFFFu);
    }

    const uint32_t race_timer = safe_mem::Read32(kRaceTimerPtrAddr, 0u);
    st.race_state = (race_timer && safe_mem::CanAccess(race_timer + 0x04u, 4u))
                        ? safe_mem::Read32(race_timer + 0x04u, 0u)
                        : 0u;

    const auto& tel = game::Telemetry();
    const auto ui_ctx = static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed));
    const bool in_save_screen = tel.in_save_screen.load(std::memory_order_relaxed);
    const bool race_countdown = tel.race_countdown.load(std::memory_order_relaxed);

    if (ui_ctx == game::UiContext::FmvUnskippable || ui_ctx == game::UiContext::FmvSkippable) {
        st.activity = Activity::ReplayOrCutscene;
    } else if (ui_ctx == game::UiContext::Garage) {
        st.activity = Activity::Garage;
        if (online::IsInOnlineRaceSession()) {
            g_saw_online_race_gen.store(0u, std::memory_order_relaxed);
            online::SetOnlineRaceSession(false);
        }
    } else if (st.game_mode == 0u) {
        st.activity = Activity::MenuOrLoading;
        if (online::IsInOnlineRaceSession()) {
            g_saw_online_race_gen.store(0u, std::memory_order_relaxed);
            online::SetOnlineRaceSession(false);
        }
    } else if (in_save_screen || (st.app_state != 0x02u && st.app_state != 0x03u)) {
        st.activity = Activity::MenuOrLoading;
    } else if (st.game_mode == 1u) {
        st.activity = Activity::ArcadeMode;
    } else if (st.game_mode != 2u) {
        st.activity = Activity::MenuOrLoading;
    } else {
        // Career mode (game_mode == 2) in driving/pause/map state:
        // Distinguish Career Cruise (ev->event_type == 1) from Career Races (Ordered, Circuit,
        // Unordered, Tournament, Club, Hookman, Autocross, Delivery, etc. -> event_type != 1).
        const bool is_cruise_event = (st.event_type == 1u);
        const bool veh_race_locked = (veh_phys_va != 0u) &&
                                     ((safe_mem::Read8(veh_phys_va + 0x15Cu, 0u) & 0x02u) != 0u);
        const bool race_timer_active = race_countdown ||
                                       (st.race_state == 2u) ||
                                       (st.race_state == 4u) ||
                                       (st.race_state == 6u) ||
                                       (st.race_state >= 7u);

        if (!is_cruise_event || veh_race_locked || race_timer_active) {
            st.activity = Activity::CareerRace;
            if (online::IsInOnlineRaceSession() && has_car && veh_phys_va != 0u) {
                st.allow_cruise_sync = true;
                g_saw_online_race_gen.store(online::GetOnlineRaceSessionGen(), std::memory_order_relaxed);
            }
        } else if (has_car && veh_phys_va != 0u) {
            st.activity = Activity::CareerCruise;
            st.allow_cruise_sync = true;
            const uint32_t cur_gen = online::GetOnlineRaceSessionGen();
            if (online::IsInOnlineRaceSession() && cur_gen != 0u &&
                g_saw_online_race_gen.load(std::memory_order_relaxed) == cur_gen) {
                g_saw_online_race_gen.store(0u, std::memory_order_relaxed);
                online::SetOnlineRaceSession(false);
            }
        } else {
            st.activity = Activity::MenuOrLoading;
        }
    }

    const uint8_t prev_raw = g_last_activity.exchange(static_cast<uint8_t>(st.activity), std::memory_order_relaxed);
    const auto prev = static_cast<Activity>(prev_raw);
    if (prev == Activity::Garage && st.activity == Activity::CareerCruise) {
        st.exited_garage = true;
    }
    if (prev != st.activity) {
        const uint64_t dedup = (static_cast<uint64_t>(prev_raw) << 16) ^
                               (static_cast<uint64_t>(st.activity) << 8) ^
                               (static_cast<uint64_t>(st.event_type & 0xFFu));
        game::objlog::LogOnlineEvent(
            false, "ACTIVITY", dedup,
            "from=%s to=%s mode=%u app=%u evType=%u raceSt=%u city=%u sync=%u",
            ActivityName(prev), ActivityName(st.activity),
            st.game_mode, st.app_state, st.event_type, st.race_state, st.city_id,
            st.allow_cruise_sync ? 1u : 0u);
    }

    return st;
}

}  // namespace online_session
}  // namespace game
