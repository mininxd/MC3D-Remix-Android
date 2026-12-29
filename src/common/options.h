#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <string>

// the game's settings, in the settings file through app::kGame.options
namespace game {

inline constexpr const char* kLanguages[] = {"int", "fra", "deu", "ita", "esp"};

struct Options {
    bool touch_controls = true;   // mobile touch controls (auto-hides when physical gamepad is active)
    bool radar_on_top = true;       // move radar (localMap) to top when touchscreen is active
    bool auto_burnout = true;     // auto-hold Handbrake with Gas during pre-race countdown for burnout launch
    bool auto_weight_transfer = false; // auto-hold Weight Transfer when steering/wheeling/tucking on motorcycles
    uint32_t ai_difficulty = 1;   // 0 Easy, 1 Normal (stock), 2 Hard, 3 Hardcore, 4 Dumb AI
    uint32_t button_style = 0;    // 0 Xbox (default), 1 PlayStation
    uint32_t tutorial_seen = 0;   // bitmask of completed first-time touch spotlights (1=Turbo, 2=Special)
    bool skip_intros = false;
    bool fps_counter = false;
    uint32_t display_logs = 0;  // 0 Off, 1 Minimal, 2 Full, 3 Debug
    uint32_t fmv_scale = 0;
    uint32_t screen_filter = 0;
    bool reload_blur = true;
    bool bloom = true;
    uint32_t motion_blur = 1;   // 0 Off, 1 On (Low reduced native blur, default On)
    uint32_t reflections = 1;   // 0 Off, 1 On (full dynamic cubemap)
    bool debug_logging = true;  // always save log files to disk regardless of Display Logs HUD mode
    bool verbose_logs = false; // include object details and ModSDK state transitions in file logs
    uint32_t anti_aliasing = 0;  // 0 Off, 1 FXAA, 2 MSAA, 4 SSAA
    uint32_t volumetric = 0;     // 0 Off, 1 Low, 2 High
    uint32_t draw_distance = 1;
    bool map_sprite_batch = true;  // bake the fullscreen city-map sprite world transform into vertices so marker quads batch
    bool dynamic_resolution = false;
    bool frameskip = false;       // auto frameskip targeting 30 FPS when FPS drops below 30
    uint32_t dynamic_target_fps = 60;
    uint32_t dynamic_min_percent = 25;
    uint32_t dynamic_max_percent = 90;
    uint32_t dynamic_hold = 5;
    float mouse_sensitivity = 1.0f;
    float touch_sensitivity = 1.0f;
    bool invert_mouse = false;
    bool hold_aim = true;
    uint32_t fov = 70;
    uint32_t viewmodel_fov = 70;
    uint32_t walk_speed = 50;
    uint32_t left_deadzone = 0;
    uint32_t right_deadzone = 0;
    float left_sensitivity = 1.0f;
    float right_sensitivity = 1.0f;
    uint32_t audio_output = 0;
    uint32_t audio_engine = 0;  // 0 OpenSL ES (default), 2 AAudio
    std::string language = "int";
    bool infinite_ammo = false;
    uint32_t rapid_fire = 1;
    bool no_recoil = false;
    uint32_t game_speed = 100;
    bool god_mode = false;
    bool one_hit_kill = false;
    bool infinite_grenades = false;
    bool unlock_levels = false;
    bool esp = false;
    bool aimbot = false;
    bool online_mode = false;
    bool online_show_names = true;
    bool online_show_mods = true;      // always show other players' full visual modifications (paint/rims/wheels/bodykits)
    uint32_t online_name_size = 3;     // 1..10 (1=8px, 2=12px, ..., 10=44px; +4px per step, default 3=16px)
    uint32_t online_player_limit = 16; // 2..32 max remote players rendered during cruise
    bool online_dynamic_lod = false;   // beta feature: dynamically reduce distant remote player LOD when moving fast (OFF by default)
    bool online_ghost_mode = false;    // beta feature: disable car-vs-car collisions with online players/bots (OFF by default)
    bool beta_features = false;        // persisted "betaver" cheat state (unlocks Networking, Advanced Options, beta toggles)
    std::string online_nickname;  // empty = automatically use active savefile name
    std::string online_server;    // empty = Default built-in server (hidden from UI as "Default")
    std::string online_room;
    std::map<std::string, std::string> keys;
};

inline constexpr const char* kDefaultOnlineServer = "server-mc3dr.mininxd.tech";

inline bool IsDefaultOnlineServerValue(const std::string& raw) {
    if (raw.empty()) return true;
    std::string low;
    low.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c >= 'A' && c <= 'Z') low.push_back(static_cast<char>(c - 'A' + 'a'));
        else if (c != ' ' && c != '\t' && c != '\r' && c != '\n') low.push_back(static_cast<char>(c));
    }
    return low.empty() || low == "default" || low == kDefaultOnlineServer;
}

inline std::string EffectiveOnlineServer(const Options& o) {
    return IsDefaultOnlineServerValue(o.online_server) ? std::string(kDefaultOnlineServer) : o.online_server;
}

Options& Opt();
const std::string& BootLanguage();
bool HasLanguages();
bool LanguageAvailable(const std::string& code);
void Loaded();
inline std::atomic<float> g_fps{0};
inline std::atomic<bool> g_hide_hud{false};
inline std::atomic<float> g_zoom{1.0f};
inline std::atomic<bool> g_focus_paused{false};
inline std::atomic<uint32_t> g_focus_pauses{0};
void WaitWhileUnfocused();
bool HudShown();

}  // namespace game
