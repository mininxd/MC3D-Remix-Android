#include <algorithm>
#include <filesystem>
#include <iterator>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "audio/output.h"
#include "common/menu.h"
#include "common/mouse_keyboard.h"
#include "common/online_client.h"
#include "common/options.h"
#include "core/log.h"
#include "game/cheats_hook.h"

namespace game {

namespace {

bool g_online_auto_disabled_after_crash = false;

void Pad(int port, input::Pad& pad) {
    input::SeenPad(pad);
    if (port == 0) pad.connected = true;
    if (app::MenuOpen()) pad = input::Pad{.connected = pad.connected};
    else if (port == 0) input::Keyboard(pad);
}

void Rumble(int port, uint16_t& left, uint16_t& right) {
    if (port != 0 || !input::KeyboardActive()) return;
    left = 0;
    right = 0;
}

void Load(const void* table) {
    const toml::table& t = *static_cast<const toml::table*>(table);
    Options& o = Opt();
    if (o.draw_distance < 1u || o.draw_distance > 3u) o.draw_distance = 1u;
    o.touch_controls = t["touch_controls"].value_or(o.touch_controls);
    o.radar_on_top = t["radar_on_top"].value_or(o.radar_on_top);
    o.auto_burnout = t["auto_burnout"].value_or(o.auto_burnout);
    o.auto_weight_transfer = t["auto_weight_transfer"].value_or(o.auto_weight_transfer);
    o.mouse_sensitivity = float(t["mouse_sensitivity"].value_or(double(o.mouse_sensitivity)));
    o.touch_sensitivity = float(t["touch_sensitivity"].value_or(double(o.touch_sensitivity)));
    o.left_sensitivity = float(t["left_stick_sensitivity"].value_or(double(o.left_sensitivity)));
    o.right_sensitivity = float(t["right_stick_sensitivity"].value_or(double(o.right_sensitivity)));
    std::string language = t["language"].value_or(o.language);
    bool known = std::find(std::begin(kLanguages), std::end(kLanguages), language) != std::end(kLanguages);
    if (known) o.language = language;
    o.online_mode = t["online_mode"].value_or(false);
    o.online_show_names = t["online_show_names"].value_or(o.online_show_names);
    o.online_show_mods = true;  // Always enabled (hidden from Networking / Online Options UI)
    // Auto-disable Online Mode if the previous session crashed while Online Mode was active.
    {
        const char* const kCrashFlags[] = {
            "/storage/emulated/0/mc3dr/online_crash_disable.flag",
            "/sdcard/mc3dr/online_crash_disable.flag",
        };
        bool crashed_online = false;
        for (const char* p : kCrashFlags) {
            std::error_code ec;
            if (std::filesystem::exists(p, ec)) {
                crashed_online = true;
                std::filesystem::remove(p, ec);
            }
        }
        if (crashed_online && o.online_mode) {
            o.online_mode = false;
            g_online_auto_disabled_after_crash = true;
        }
    }
    o.online_name_size = std::clamp<uint32_t>(
        static_cast<uint32_t>(t["online_name_size"].value_or(int64_t(o.online_name_size))), 1u, 10u);
    o.online_player_limit = std::clamp<uint32_t>(
        static_cast<uint32_t>(t["online_player_limit"].value_or(int64_t(o.online_player_limit))), 2u, 32u);
    o.map_sprite_batch = t["map_sprite_batch"].value_or(o.map_sprite_batch);
    o.online_dynamic_lod = t["online_dynamic_lod"].value_or(o.online_dynamic_lod);
    o.online_ghost_mode = t["online_ghost_mode"].value_or(o.online_ghost_mode);
    o.beta_features = t["beta_features"].value_or(o.beta_features);
    o.online_nickname = t["online_nickname"].value_or(o.online_nickname);
    {
        std::string srv = t["online_server"].value_or(std::string{});
        o.online_server = IsDefaultOnlineServerValue(srv) ? std::string{} : srv;
    }
    o.online_room = t["online_room"].value_or(o.online_room);
    if (o.online_nickname == "Player") o.online_nickname.clear();
    if (const toml::table* keys = t["keys"].as_table())
        for (auto&& [id, value] : *keys)
            if (auto v = value.value<std::string>()) o.keys[std::string(id.str())] = *v;
}

void Init() {
    BootLanguage();
    input::LoadBindings();
    Opt().debug_logging = true;
    cheats::SyncPersistedBetaCheat();
    if (Opt().audio_engine != audio::kEngineAAudio) {
        Opt().audio_engine = audio::kEngineOpenSLES;
    }
    audio::SetOutputMode(Opt().audio_output);
    audio::SetAudioEngine(Opt().audio_engine);
    if (g_online_auto_disabled_after_crash) {
        g_online_auto_disabled_after_crash = false;
        LOGW("online: automatically disabled Online Mode after previous crash");
        app::Save();
    }
    const bool online_enabled = Opt().online_mode;
    online::SetPlayerRenderLimit(Opt().online_player_limit);
    online::SyncConfig(online_enabled, EffectiveOnlineServer(Opt()), cheats::EffectiveOnlineNickname(), cheats::EffectiveOnlineRoom());
}

void Save(void* table) {
    toml::table& t = *static_cast<toml::table*>(table);
    const Options& o = Opt();
    t.insert("touch_controls", o.touch_controls);
    t.insert("radar_on_top", o.radar_on_top);
    t.insert("auto_burnout", o.auto_burnout);
    t.insert("auto_weight_transfer", o.auto_weight_transfer);
    t.insert("mouse_sensitivity", double(o.mouse_sensitivity));
    t.insert("touch_sensitivity", double(o.touch_sensitivity));
    t.insert("left_stick_sensitivity", double(o.left_sensitivity));
    t.insert("right_stick_sensitivity", double(o.right_sensitivity));
    t.insert("language", o.language);
    t.insert("map_sprite_batch", o.map_sprite_batch);
    t.insert("online_mode", o.online_mode);
    t.insert("online_show_names", o.online_show_names);
    t.insert("online_show_mods", o.online_show_mods);
    t.insert("online_name_size", int64_t(std::clamp<uint32_t>(o.online_name_size, 1u, 10u)));
    t.insert("online_player_limit", int64_t(std::clamp<uint32_t>(o.online_player_limit, 2u, 32u)));
    t.insert("online_dynamic_lod", o.online_dynamic_lod);
    t.insert("online_ghost_mode", o.online_ghost_mode);
    t.insert("beta_features", o.beta_features);
    t.insert("online_nickname", o.online_nickname);
    t.insert("online_server", o.online_server);
    t.insert("online_room", o.online_room);
    toml::table keys;
    for (const auto& [id, value] : o.keys) keys.insert(id, value);
    t.insert("keys", keys);
}

}  // namespace

Options& Opt() {
    static Options o;
    return o;
}

const std::string& BootLanguage() {
    static const std::string language = Opt().language;
    return language;
}

bool HasLanguages() { return false; }
bool LanguageAvailable(const std::string& code) { return code == "int"; }
bool HudShown() { return true; }

}  // namespace game

const app::GameInfo app::kGame = {
    .title = L"Midnight Club 3: DUB Edition Remix",
    .short_title = L"MC3D Remix",
    .name = L"MC3D Remix",
    .log = "mc3dr",
    .settings = "mc3dr.toml",
    .splash = nullptr,
    .missing = L"Put the game in the mc3dr folder on the phone's storage (/storage/emulated/0/mc3dr or /sdcard/mc3dr): its disc image (.iso), or default.xbe with assets_x.dat beside it.",
    .images = {{"default.xbe", "MC3D Remix"}},
    .options = {{"fps_counter", &game::Opt().fps_counter, nullptr},
                {"display_logs", nullptr, &game::Opt().display_logs},
                {"verbose_logs", &game::Opt().verbose_logs, nullptr},
                {"ai_difficulty", nullptr, &game::Opt().ai_difficulty},
                {"button_style", nullptr, &game::Opt().button_style},
                {"tutorial_seen", nullptr, &game::Opt().tutorial_seen},
                {"bloom", &game::Opt().bloom, nullptr},
                {"motion_blur", nullptr, &game::Opt().motion_blur},
                {"reflections", nullptr, &game::Opt().reflections},
                {"draw_distance", nullptr, &game::Opt().draw_distance},
                {"anti_aliasing", nullptr, &game::Opt().anti_aliasing},
                {"volumetric", nullptr, &game::Opt().volumetric},
                {"screen_filter", nullptr, &game::Opt().screen_filter},
                {"left_stick_deadzone", nullptr, &game::Opt().left_deadzone},
                {"right_stick_deadzone", nullptr, &game::Opt().right_deadzone},
                {"dynamic_resolution", &game::Opt().dynamic_resolution, nullptr},
                {"frameskip", &game::Opt().frameskip, nullptr},
                {"dynamic_target_fps", nullptr, &game::Opt().dynamic_target_fps},
                {"dynamic_min_percent", nullptr, &game::Opt().dynamic_min_percent},
                {"dynamic_max_percent", nullptr, &game::Opt().dynamic_max_percent},
                {"dynamic_hold", nullptr, &game::Opt().dynamic_hold},
                {"audio_output", nullptr, &game::Opt().audio_output},
                {"audio_engine", nullptr, &game::Opt().audio_engine}},
    .load = game::Load,
    .save = game::Save,
    .init = game::Init,
    .loaded = game::Loaded,
    .ui = app::DrawUi,
    .pad = game::Pad,
    .rumble = game::Rumble,
};
