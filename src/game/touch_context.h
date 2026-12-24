#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace game {

// Live game/UI context used by mobile touch controls to show only minimal relevant buttons.
enum class UiContext : uint8_t {
    MainMenu = 0,        // Frontend, Pause Menu, Options, Save Select -> D-Pad + OK + Back
    Garage = 1,          // Garage / Showroom -> Full 4-way D-Pad + OK + Back + Native Touch Car Orbit
    Gameplay = 2,        // Driving / Racing / Cruise -> Tall Steer/Gas/Brake + dynamic NOS/Turbo/Special + Radio swipe
    Loading = 3,         // Loading screen / Transition -> hide all buttons
    FmvUnskippable = 4,  // Boot Rockstar/Legal intro -> hide all buttons
    FmvSkippable = 5,    // Skippable FMV/Cutscene -> hide all buttons except animated hold-to-skip start.svg
};

// Gameplay actions synced live from MC3D's in-game Controller Configuration / Custom Remap table
// (0x00558848 + active_config * 0x140).
enum class GameAction : uint8_t {
    SteerAxis = 0,   // MC3D action 0x00 STEER_AXIS
    Gas,             // MC3D action 0x02 GAS (fallback 0x04)
    Brake,           // MC3D action 0x03 BRAKE
    Handbrake,       // MC3D action 0x07 HANDBRAKE
    WeightTransfer,  // MC3D action 0x08 WEIGHT_XFER
    Nitro,           // MC3D action 0x09 NITRO (also activates slipstream turbo)
    LookBack,        // MC3D action 0x0A LOOKBACK
    Camera,          // MC3D action 0x0B CAM_UP
    Map,             // MC3D action 0x0D MAP
    FlashLights,     // MC3D action 0x10 HEADLIGHTS
    Pause,           // MC3D action 0x12 PAUSE
    RadioNext,       // MC3D action 0x14 MUSIC_UP
    RadioPrev,       // MC3D action 0x15 MUSIC_DOWN
    Hydraulics,      // MC3D action 0x1A HYDRAULICS toggle
    Special,         // MC3D action 0x23 IN_ZONE
    Count,
};

struct RemapSlot {
    std::atomic<uint32_t> dev{0};  // MC3D device type: 0x06=buttons, 0x08=analog trigger, 0x09=axis/dir
    std::atomic<uint32_t> key{0};  // MC3D key/bitmask code
};

struct TouchTelemetry {
    std::atomic<bool> weight_transfer_held{false};
    std::atomic<float> steer_axis{0.0f};
    std::atomic<float> lean_axis{0.0f};
    std::atomic<uint8_t> ui_context{static_cast<uint8_t>(UiContext::Loading)};
    std::atomic<bool> has_nos{false};        // player car has NOS purchased (max_nos > 0)
    std::atomic<bool> has_hydraulics{false}; // player car has hydraulics installed ([vehHydraulics + 0x0C] != 0)
    std::atomic<bool> hydraulics_active{false}; // player car hydraulics mode currently engaged ([vehHydraulics + 0x10] != 0)
    std::atomic<bool> turbo_ready{false};    // slipstream turbo filled AND car speed >= 10 km/h (not burnout)
    std::atomic<bool> special_ready{false};  // special ability meter ready/active (>= 25% or active)
    std::atomic<bool> special_full{false};   // special ability meter 100% filled and not yet active
    std::atomic<int8_t> special_type{-1};    // 0 = Zone, 1 = Agro, 2 = Roar, -1 = None
    std::atomic<float> tutorial_time_scale{1.0f}; // smooth 0.10x..1.0x slow-mo during first-time touch spotlight
    std::atomic<float> speed_kmh{0.0f};      // current car speed in km/h
    std::atomic<bool> is_bike{false};        // true when riding a Chopper (5) or Sport Bike (6)
    std::atomic<bool> race_intro{false};     // true during pre-race cinematic preview before 3-2-1 countdown
    std::atomic<bool> race_countdown{false}; // true during pre-race 3-2-1 staging countdown before GO!
    std::atomic<bool> flash_challenge_ready{false}; // true when in range to flash high beams to challenge rival/event
    std::atomic<bool> in_save_screen{false}; // true on Load/Save Profile screen (show Delete trash icon)
    std::atomic<bool> in_city_map{false};    // true on Full City Map screen (show top-left < > city switch arrows)
    std::atomic<bool> in_garage_custom_color{false};  // true when Garage custom color/brightness editor is open
    std::atomic<bool> in_game_pause{false};  // true on the in-race/cruise pause menu (touch orbits the paused camera)
    std::atomic<uint64_t> fmv_frame_ms{0};   // steady clock ms of last active Bink FMV frame
    std::atomic<bool> fmv_unskippable{true}; // true during unskippable boot Rockstar/Legal movie
    std::atomic<uint32_t> up_ring_va{0};   // transient DrawVerticesUP ring guest base
    std::atomic<uint32_t> up_ring_bytes{0}; // transient DrawVerticesUP ring byte span
    std::array<RemapSlot, static_cast<size_t>(GameAction::Count)> bindings{};

    // Native direct-touch Garage/Pause polar camera orbit, zoom & FOV deltas (bypasses Right-Stick analog simulation)
    std::mutex garage_orbit_lock;
    float garage_orbit_dyaw = 0.0f;
    float garage_orbit_dpitch = 0.0f;
    float garage_orbit_dzoom = 0.0f;
    float garage_orbit_dfov = 0.0f;
    std::atomic<bool> garage_orbit_touching{false};

    // Active race/driving orbit camera (orbit only — no zoom, no FOV; strict per-finger isolation)
    std::atomic<float> race_orbit_dyaw{0.0f};
    std::atomic<float> race_orbit_dpitch{0.0f};
    std::atomic<bool> race_orbit_touching{false};
    std::atomic<float> race_orbit_rs_x{0.0f};
    std::atomic<float> race_orbit_rs_y{0.0f};
    std::atomic<bool> race_orbit_rs_active{false};

    // Fullscreen City Map (navsys_x.xbck) vector prompt button capture -> HD Xbox/PlayStation icon replacement
    struct NavVectorIcon {
        int8_t btn_id = -1;     // XboxBtnId: A=0, B=1, X=2, Y=3, LT=6, RT=7, Back=10
        int8_t btn_id2 = -1;    // optional second icon for pairs (e.g. LT + RT for "triggers")
        float nx0 = 0.0f, ny0 = 0.0f, nx1 = 0.0f, ny1 = 0.0f;
    };
    struct NavBox {
        int8_t btn_id = -1;
        float nx0 = 0.0f, ny0 = 0.0f, nx1 = 0.0f, ny1 = 0.0f;
    };
    std::atomic<bool> nav_triggers_capture{false};
    std::atomic<bool> nav_triggers_valid{false};
    std::atomic<float> nav_triggers_nx0{1e9f};
    std::atomic<float> nav_triggers_ny0{1e9f};
    std::atomic<float> nav_triggers_nx1{-1e9f};
    std::atomic<float> nav_triggers_ny1{-1e9f};
    std::atomic<bool> nav_prompt_capture{false};
    std::atomic<int8_t> nav_prompt_shape_btn{-1};
    std::atomic<int8_t> nav_label_btn_id{-1};
    std::vector<NavBox> nav_prompt_shapes;
    std::vector<NavBox> nav_prompt_labels;
    std::mutex nav_icons_lock;
    std::vector<NavVectorIcon> nav_icons;
};

inline TouchTelemetry& Telemetry() {
    static TouchTelemetry t;
    return t;
}

inline void AddGarageTouchOrbit(float dyaw, float dpitch, float dzoom, float dfov = 0.0f) {
    auto& t = Telemetry();
    std::lock_guard<std::mutex> lock(t.garage_orbit_lock);
    t.garage_orbit_dyaw += dyaw;
    t.garage_orbit_dpitch += dpitch;
    t.garage_orbit_dzoom += dzoom;
    t.garage_orbit_dfov += dfov;
}

inline void SetGarageTouchActive(bool active) {
    Telemetry().garage_orbit_touching.store(active, std::memory_order_relaxed);
}

inline void ClearGarageTouchOrbit() {
    auto& t = Telemetry();
    std::lock_guard<std::mutex> lock(t.garage_orbit_lock);
    t.garage_orbit_dyaw = 0.0f;
    t.garage_orbit_dpitch = 0.0f;
    t.garage_orbit_dzoom = 0.0f;
    t.garage_orbit_dfov = 0.0f;
    t.garage_orbit_touching.store(false, std::memory_order_relaxed);
}

inline bool ConsumeGarageTouchOrbit(float& dyaw, float& dpitch, float& dzoom, float* out_dfov = nullptr) {
    auto& t = Telemetry();
    std::lock_guard<std::mutex> lock(t.garage_orbit_lock);
    dyaw = t.garage_orbit_dyaw;
    dpitch = t.garage_orbit_dpitch;
    dzoom = t.garage_orbit_dzoom;
    const float dfov = t.garage_orbit_dfov;
    t.garage_orbit_dyaw = 0.0f;
    t.garage_orbit_dpitch = 0.0f;
    t.garage_orbit_dzoom = 0.0f;
    t.garage_orbit_dfov = 0.0f;
    if (out_dfov) *out_dfov = dfov;
    return (dyaw != 0.0f || dpitch != 0.0f || dzoom != 0.0f || (out_dfov != nullptr && dfov != 0.0f));
}

inline void AtomicAddFloat(std::atomic<float>& target, float delta) {
    float cur = target.load(std::memory_order_relaxed);
    while (!target.compare_exchange_weak(cur, cur + delta, std::memory_order_relaxed, std::memory_order_relaxed)) {
    }
}

inline void AddRaceTouchOrbit(float dyaw, float dpitch) {
    auto& t = Telemetry();
    if (dyaw != 0.0f) AtomicAddFloat(t.race_orbit_dyaw, dyaw);
    if (dpitch != 0.0f) AtomicAddFloat(t.race_orbit_dpitch, dpitch);
}

inline void SetRaceTouchOrbitActive(bool active) {
    Telemetry().race_orbit_touching.store(active, std::memory_order_relaxed);
}

inline bool ConsumeRaceTouchOrbit(float& dyaw, float& dpitch) {
    auto& t = Telemetry();
    dyaw = t.race_orbit_dyaw.exchange(0.0f, std::memory_order_relaxed);
    dpitch = t.race_orbit_dpitch.exchange(0.0f, std::memory_order_relaxed);
    return (dyaw != 0.0f || dpitch != 0.0f);
}

inline void SetRaceOrbitStick(float rs_x, float rs_y, bool active) {
    auto& t = Telemetry();
    t.race_orbit_rs_x.store(active ? rs_x : 0.0f, std::memory_order_relaxed);
    t.race_orbit_rs_y.store(active ? rs_y : 0.0f, std::memory_order_relaxed);
    t.race_orbit_rs_active.store(active, std::memory_order_relaxed);
}

inline void ResetRaceTouchOrbit() {
    auto& t = Telemetry();
    t.race_orbit_dyaw.store(0.0f, std::memory_order_relaxed);
    t.race_orbit_dpitch.store(0.0f, std::memory_order_relaxed);
    t.race_orbit_touching.store(false, std::memory_order_relaxed);
    t.race_orbit_rs_x.store(0.0f, std::memory_order_relaxed);
    t.race_orbit_rs_y.store(0.0f, std::memory_order_relaxed);
    t.race_orbit_rs_active.store(false, std::memory_order_relaxed);
}

void NotifyFmvOpen(const char* name);
void NotifyFmvFrame();
void UpdateTouchTelemetry();

}  // namespace game
