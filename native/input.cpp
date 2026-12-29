// controllers through SDL on Android: as the SDK's runtime/core/input.cpp reads them, but the plug events come from
// the main thread's event loop (Android's input reaches SDL there), and port 0 also takes the touch controls
#include "core/input.h"

#include <jni.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include <SDL3/SDL.h>

#include "app/app.h"
#include "common/mouse_keyboard.h"
#include "common/options.h"
#include "core/log.h"
#include "game/cheats_hook.h"
#include "game/mod_controls.h"
#include "game/mod_radio.h"
#include "game/touch_context.h"
#include "host.h"

namespace input {

namespace {

// a controller takes the lowest free port when it is plugged in and keeps it until it is unplugged
std::mutex g_lock;
SDL_Gamepad* g_pads[4] = {};

constexpr SDL_GamepadButton kButtons[] = {
    SDL_GAMEPAD_BUTTON_DPAD_UP,    SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_START,     SDL_GAMEPAD_BUTTON_BACK,
    SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK};
constexpr SDL_GamepadButton kAnalog[] = {SDL_GAMEPAD_BUTTON_SOUTH,          SDL_GAMEPAD_BUTTON_EAST,
                                        SDL_GAMEPAD_BUTTON_WEST,           SDL_GAMEPAD_BUTTON_NORTH,
                                        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER};

// SDL's Android driver puts the descriptor CRC in the GUID. Its instance ID
// is unrelated to InputDevice.getId(), and its joystick path is always null.
uint64_t PadIdentity(Uint16 vendor, Uint16 product, Uint16 crc) {
    return (1ull << 48) | (uint64_t(vendor) << 32) | (uint64_t(vendor ? product : 0) << 16) | crc;
}

struct PadMapping {
    uint64_t identity = 0;
    uint16_t keys = 0;
    bool hidapi = false;
};
std::mutex g_loose_lock;
PadMapping g_mappings[4];

void MapPad(int port, SDL_Gamepad* pad) {
    PadMapping mapping;
    if (pad) {
        const SDL_GUID guid = SDL_GetGamepadGUIDForID(SDL_GetGamepadID(pad));
        Uint16 vendor, product, crc;
        SDL_GetJoystickGUIDInfo(guid, &vendor, &product, nullptr, &crc);
        mapping.identity = PadIdentity(vendor, product, crc);
        mapping.hidapi = vendor && guid.data[14] == 'h';
        for (int i = 0; i < 8; ++i)
            if (SDL_GamepadHasButton(pad, kButtons[i])) mapping.keys |= 1u << (8 + i);
        for (int i = 0; i < 6; ++i)
            if (SDL_GamepadHasButton(pad, kAnalog[i])) mapping.keys |= 1u << i;
        if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER)) mapping.keys |= 1u << 6;
        if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) mapping.keys |= 1u << 7;
    }
    std::lock_guard lock(g_loose_lock);
    g_mappings[port] = mapping;
}

bool Mapped(uint64_t identity, uint16_t key = 0) {
    if (!identity) return false;
    for (const auto& m : g_mappings) {
        // HIDAPI supplies its own device name and handles input outside Android's key stream.
        if (m.hidapi && (m.identity >> 16) == (identity >> 16)) return true;
        if (m.identity == identity) return !key || (m.keys & key);
    }
    return false;
}

void AddPad(SDL_JoystickID id) {
    for (SDL_Gamepad* pad : g_pads)
        if (pad && SDL_GetGamepadID(pad) == id) return;
    SDL_Gamepad** slot = std::find(std::begin(g_pads), std::end(g_pads), nullptr);
    if (slot == std::end(g_pads)) return;
    *slot = SDL_OpenGamepad(id);
    MapPad(int(slot - g_pads), *slot);
    const char* name = *slot ? SDL_GetGamepadName(*slot) : SDL_GetError();
    LOGI("input: controller %d %s: %s", int(slot - g_pads) + 1, *slot ? "plugged in" : "failed to open", name ? name : "");
}

void RemovePad(SDL_JoystickID id) {
    for (int i = 0; i < 4; i++) {
        if (!g_pads[i] || SDL_GetGamepadID(g_pads[i]) != id) continue;
        SDL_CloseGamepad(g_pads[i]);
        g_pads[i] = nullptr;
        MapPad(i, nullptr);
        LOGI("input: controller %d unplugged", i + 1);
    }
}

void Read(SDL_Gamepad* pad, Pad& p) {
    p.connected = true;
    for (int i = 0; i < 8; i++) p.buttons |= uint16_t(SDL_GetGamepadButton(pad, kButtons[i]) << i);
    for (int i = 0; i < 6; i++) p.analog[i] = SDL_GetGamepadButton(pad, kAnalog[i]) ? 0xFF : 0;
    auto axis = [&](SDL_GamepadAxis a) { return int(SDL_GetGamepadAxis(pad, a)); };
    // 0 to 32767 into 0 to 255
    p.analog[6] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER), 0) >> 7);
    p.analog[7] = uint8_t(std::max(axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), 0) >> 7);
    // SDL's sticks have y down; not plain negation: -32768 has no positive
    p.lx = int16_t(axis(SDL_GAMEPAD_AXIS_LEFTX));
    p.ly = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_LEFTY));
    p.rx = int16_t(axis(SDL_GAMEPAD_AXIS_RIGHTX));
    p.ry = int16_t(-1 - axis(SDL_GAMEPAD_AXIS_RIGHTY));
}

// A controller Android hands over without its device: some phones' game services (MIUI's on a Redmi Note 8 Pro)
// take a DualShock 4 and pass its buttons and sticks on as a virtual device, which SDL takes for no controller.
// MC3DActivity sends those here as Android's key codes and axes; they play port 0.
struct Loose {
    uint16_t keys = 0;
    Pad axes;
};
std::unordered_map<int, Loose> g_loose;

// Post-overlay anti-stuck-button latch: if any gamepad/loose/touch button was still physically held
// (or missed ACTION_UP due to overlay focus change) when an overlay closes, suppress it until it
// actually reads released, plus a brief grace window blocking Confirm (A) so closing never clicks behind.
std::atomic<bool> g_overlay_latch_armed{false};
std::atomic<uint64_t> g_overlay_close_grace_until_ms{0};
uint16_t g_suppress_buttons = 0;
bool g_suppress_analog[8] = {};

uint64_t InputNowMs() {
    auto since = std::chrono::steady_clock::now().time_since_epoch();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(since).count()) + 1u;
}

// Android's key code as the pad's: a button bit (dpad, start, back, thumbs) or an analog button, -1 for neither
void LooseKey(int code, int& bit, int& analog) {
    bit = analog = -1;
    switch (code) {
        case 19: bit = 0; break;    // DPAD_UP
        case 20: bit = 1; break;    // DPAD_DOWN
        case 21: bit = 2; break;    // DPAD_LEFT
        case 22: bit = 3; break;    // DPAD_RIGHT
        case 108: bit = 4; break;   // BUTTON_START (Options)
        case 109: bit = 5; break;   // BUTTON_SELECT (Share)
        case 106: bit = 6; break;   // BUTTON_THUMBL
        case 107: bit = 7; break;   // BUTTON_THUMBR
        case 96: analog = 0; break;   // BUTTON_A (cross)
        case 97: analog = 1; break;   // BUTTON_B (circle)
        case 99: analog = 2; break;   // BUTTON_X (square)
        case 100: analog = 3; break;  // BUTTON_Y (triangle)
        case 103: analog = 4; break;  // BUTTON_R1: black
        case 102: analog = 5; break;  // BUTTON_L1: white
        case 104: analog = 6; break;  // BUTTON_L2
        case 105: analog = 7; break;  // BUTTON_R2
        default: break;
    }
}

int16_t Axis(float v) { return int16_t(std::clamp(v, -1.0f, 1.0f) * 32767.0f); }
uint8_t Trigger(float v) { return uint8_t(std::clamp(v, 0.0f, 1.0f) * 255.0f); }

void MergeLoose(Pad& p) {
    std::lock_guard lock(g_loose_lock);
    auto stick = [](int16_t& x, int16_t& y, int16_t sx, int16_t sy) {
        if (int64_t(sx)*sx + int64_t(sy)*sy > int64_t(x)*x + int64_t(y)*y) {
            x = sx;
            y = sy;
        }
    };
    for (const auto& [id, l] : g_loose) {
        p.connected = true;
        p.buttons |= (l.keys >> 8) | l.axes.buttons;
        for (int i = 0; i < 8; ++i)
            p.analog[i] = l.keys & (1u << i) ? 255 : std::max(p.analog[i], l.axes.analog[i]);
        stick(p.lx, p.ly, l.axes.lx, l.axes.ly);
        stick(p.rx, p.ry, l.axes.rx, l.axes.ry);
    }
}

// A stick's dead zone is radial: a push in any direction counts once it is deadzone percent of the way out, and
// the travel past it runs from rest to full again, times the sensitivity. Axial dead zones (each axis on its own)
// would make a slow turn snap to the axes. The game keeps its own dead zone: at 0 and 1 the stick passes as it is,
// each axis clamped to its range rather than the pair to a circle, as the console's sticks reach the corners.
void Shape(int16_t& x, int16_t& y, uint32_t deadzone, float sensitivity) {
    if (!deadzone && sensitivity == 1.0f) return;
    constexpr float kFull = 32767.0f;
    float fx = float(x) / kFull, fy = float(y) / kFull;
    float m = std::sqrt(fx * fx + fy * fy);
    float dz = std::min(float(deadzone), 90.0f) / 100.0f;
    if (m <= dz) {
        x = y = 0;
        return;
    }
    float k = (m - dz) / (1.0f - dz) * sensitivity / m;
    x = Axis(fx * k);
    y = Axis(fy * k);
}

void ShapeSticks(Pad& p) {
    const game::Options& o = game::Opt();
    Shape(p.lx, p.ly, o.left_deadzone, o.left_sensitivity);
    Shape(p.rx, p.ry, o.right_deadzone, o.right_sensitivity);
}

}  // namespace

extern "C" JNIEXPORT jlong JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativePadIdentity(
        JNIEnv* env, jclass, jint vendor, jint product, jstring descriptor) {
    if (!descriptor) return 0;
    const char* text = env->GetStringUTFChars(descriptor, nullptr);
    if (!text) return 0;
    auto identity = PadIdentity(vendor, product, SDL_crc16(0, text, std::strlen(text)));
    env->ReleaseStringUTFChars(descriptor, text);
    return identity;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeLooseKey(
        JNIEnv*, jclass, jint device, jlong identity, jint code, jboolean down, jboolean repeat) {
    int bit, analog;
    LooseKey(code, bit, analog);
    if (bit < 0 && analog < 0) return false;
    const uint16_t mask = 1u << (bit >= 0 ? bit + 8 : analog);
    std::lock_guard lock(g_loose_lock);
    // A press started before SDL opened must stay on its original route until release.
    auto it = g_loose.find(device);
    if (it != g_loose.end() && (it->second.keys & mask)) {
        if (!down) it->second.keys &= ~mask;
        return true;
    }
    if (!down || repeat || Mapped(identity, mask)) return false;
    if (it == g_loose.end()) LOGI("input: forwarding Android controller %d to port 1", device);
    g_loose[device].keys |= mask;
    return true;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeLooseAxes(
        JNIEnv*, jclass, jint device, jlong identity, jfloat lx, jfloat ly, jfloat rx, jfloat ry,
        jfloat lt, jfloat rt, jfloat hx, jfloat hy) {
    std::lock_guard lock(g_loose_lock);
    if (Mapped(identity)) {
        auto it = g_loose.find(device);
        if (it != g_loose.end()) it->second.axes = {};
        return false;
    }
    auto& axes = g_loose[device].axes;
    axes.lx = Axis(lx);
    axes.ly = Axis(-ly);
    axes.rx = Axis(rx);
    axes.ry = Axis(-ry);
    axes.analog[6] = Trigger(lt);
    axes.analog[7] = Trigger(rt);
    axes.buttons = (hy < -.5f) | ((hy > .5f) << 1) | ((hx < -.5f) << 2) | ((hx > .5f) << 3);
    return true;
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeLooseRemove(JNIEnv*, jclass, jint device) {
    std::lock_guard lock(g_loose_lock);
    g_loose.erase(device);
}

extern "C" JNIEXPORT void JNICALL
Java_io_github_mininxd_midnightclub3remixrecomp_MC3DActivity_nativeLooseRelease(JNIEnv*, jclass) {
    std::lock_guard lock(g_loose_lock);
    g_loose.clear();
}

void Init() {
    int v = SDL_GetVersion();
    LOGI("input: SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
    std::lock_guard lock(g_lock);
    int count = 0;
    if (SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
        for (int i = 0; i < count; i++) AddPad(ids[i]);
        SDL_free(ids);
    }
}

void OnPadEvent(const SDL_Event& e) {
    std::lock_guard lock(g_lock);
    if (e.type == SDL_EVENT_GAMEPAD_ADDED) AddPad(e.gdevice.which);
    else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) RemovePad(e.gdevice.which);
    else if (e.type == SDL_EVENT_GAMEPAD_REMAPPED) {
        for (int i = 0; i < 4; ++i)
            if (g_pads[i] && SDL_GetGamepadID(g_pads[i]) == e.gdevice.which) MapPad(i, g_pads[i]);
    }
}

bool ControllerOptionsAvailable() {
    // Touch controls take precedence over connected/virtual devices in the Options menu.
    if (TouchActive()) return false;
    // Touch and forwarded Android key events can synthesize port 0 without a device.
    std::lock_guard lock(g_lock);
    for (auto* pad : g_pads) {
        if (pad && SDL_GamepadConnected(pad) && !SDL_IsJoystickVirtual(SDL_GetGamepadID(pad))) return true;
    }
    return false;
}

void NotifyOverlayClosed() {
    {
        std::lock_guard lock(g_loose_lock);
        g_loose.clear();
    }
    g_overlay_close_grace_until_ms.store(InputNowMs() + 240u, std::memory_order_relaxed);
    g_overlay_latch_armed.store(true, std::memory_order_release);
}

Pad Poll(int port) {
    Pad p;
    {
        std::lock_guard lock(g_lock);
        if (SDL_Gamepad* pad = port >= 0 && port < 4 ? g_pads[port] : nullptr) Read(pad, p);
    }
    // a controller pushed past a rest, not just plugged in
    constexpr int16_t kStickPushed = 16000;
    auto pushed = [](int16_t v) { return v > kStickPushed || v < -kStickPushed; };
    if (port == 0) MergeLoose(p);
    ShapeSticks(p);
    const Pad raw_pad = p;
    bool analog = std::any_of(std::begin(p.analog), std::end(p.analog), [](uint8_t a) { return a > 0x40; });
    if (p.buttons || analog || pushed(p.lx) || pushed(p.ly) || pushed(p.rx) || pushed(p.ry)) touch::PadUsed();
    const bool exclusive = port == 0 && game::mods::controls::CapturePad(p, !host::IsAdvancedOptionsOpen(), InputNowMs());
    if (port == 0 && p.connected && !exclusive) game::cheats::ProcessGamepadQuickChat(p);
    if (port == 0) {
        const auto& tel = game::Telemetry();
        const bool in_gameplay =
            static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) == game::UiContext::Gameplay;
        const bool allow_rs_orbit =
            !exclusive && p.connected && in_gameplay && !host::IsAdvancedOptionsOpen() &&
            !tel.in_game_pause.load(std::memory_order_relaxed) &&
            !tel.in_city_map.load(std::memory_order_relaxed) &&
            !tel.in_save_screen.load(std::memory_order_relaxed) &&
            !tel.hydraulics_active.load(std::memory_order_relaxed) &&
            !game::cheats::IsGamepadQuickChatOpen();
        if (allow_rs_orbit) {
            float rs_x = float(p.rx) / 32767.0f;
            float rs_y = float(p.ry) / 32767.0f;
            // Avoid bumping pitch when flicking RS straight up/down to open MP Quick Chat.
            if (game::cheats::IsGamepadQuickChatEligible() &&
                std::abs(int(p.ry)) > 16000 && std::abs(int(p.ry)) * 10 > std::abs(int(p.rx)) * 14) {
                rs_y = 0.0f;
            }
            const float mag = std::hypot(rs_x, rs_y);
            constexpr float kRsDeadzone = 0.14f;
            if (mag > kRsDeadzone) {
                const float scale = std::min(1.0f, (mag - kRsDeadzone) / (1.0f - kRsDeadzone)) / mag;
                game::SetRaceOrbitStick(rs_x * scale, rs_y * scale, true);
            } else {
                game::SetRaceOrbitStick(0.0f, 0.0f, false);
            }
        } else {
            game::SetRaceOrbitStick(0.0f, 0.0f, false);
        }
    }
    touch::Apply(port, p);
    if (app::kGame.pad) app::kGame.pad(port, p);
    if (port == 0) {
        if (host::IsAdvancedOptionsOpen()) {
            p.buttons = 0;
            std::memset(p.analog, 0, sizeof(p.analog));
            p.lx = p.ly = p.rx = p.ry = 0;
        } else {
            if (g_overlay_latch_armed.exchange(false, std::memory_order_acq_rel)) {
                g_suppress_buttons |= p.buttons;
                for (int i = 0; i < 8; ++i) {
                    if (p.analog[i] > 0x40) g_suppress_analog[i] = true;
                }
            }
            if (g_suppress_buttons != 0u) {
                g_suppress_buttons &= p.buttons;
                p.buttons &= static_cast<uint16_t>(~g_suppress_buttons);
            }
            for (int i = 0; i < 8; ++i) {
                if (g_suppress_analog[i]) {
                    if (p.analog[i] <= 0x40) {
                        g_suppress_analog[i] = false;
                    } else {
                        p.analog[i] = 0;
                    }
                }
            }
            const uint64_t grace_until = g_overlay_close_grace_until_ms.load(std::memory_order_relaxed);
            if (grace_until != 0u && InputNowMs() < grace_until) {
                p.analog[0] = 0;  // Suppress stray Confirm (A) immediately after closing overlay
                p.analog[1] = 0;  // Suppress stray Back (B) immediately after closing overlay
            }
        }
        auto& tel = game::Telemetry();
        static bool s_prev_radio_next = false;
        static bool s_prev_radio_prev = false;
        const bool allow_radio_controls =
            !exclusive && !host::IsAdvancedOptionsOpen() &&
            game::mods::radio::ShouldInterceptControls() &&
            static_cast<game::UiContext>(tel.ui_context.load(std::memory_order_relaxed)) == game::UiContext::Gameplay &&
            !tel.in_game_pause.load(std::memory_order_relaxed) &&
            !tel.in_city_map.load(std::memory_order_relaxed) &&
            !tel.in_save_screen.load(std::memory_order_relaxed);
        if (allow_radio_controls) {
            const bool next_held = touch::RadioControlHeld(p, true, true);
            const bool prev_held = touch::RadioControlHeld(p, false, true);
            if (next_held && !s_prev_radio_next) {
                game::mods::radio::NextTrack();
            } else if (prev_held && !s_prev_radio_prev) {
                game::mods::radio::PrevTrack();
            }
            s_prev_radio_next = next_held;
            s_prev_radio_prev = prev_held;
        } else {
            s_prev_radio_next = false;
            s_prev_radio_prev = false;
        }
        // Read the same steering channel as touch::ApplyRemappedSteer after overlay suppression.
        const auto& slot = tel.bindings[static_cast<size_t>(game::GameAction::SteerAxis)];
        const auto key = slot.dev.load(std::memory_order_relaxed) == 0x09u ? slot.key.load(std::memory_order_relaxed) : 0u;
        auto axis = [](int16_t value) { return std::clamp(float(value) / 32767.0f, -1.0f, 1.0f); };
        const float dpad = float((p.buttons >> 3) & 1u) - float((p.buttons >> 2) & 1u);
        const float steer = key == 0x0Cu ? dpad : axis(key == 2u ? p.rx : p.lx);
        tel.steer_axis.store(steer, std::memory_order_relaxed);
        tel.lean_axis.store(axis(p.ly), std::memory_order_relaxed);
        tel.weight_transfer_held.store(touch::WeightTransferHeld(p), std::memory_order_relaxed);
        if (static_cast<game::UiContext>(tel.ui_context.load()) == game::UiContext::Gameplay &&
            !tel.in_game_pause && !tel.in_city_map && !tel.in_save_screen && !host::IsAdvancedOptionsOpen()) {
            touch::CaptureModControls(p, steer, exclusive ? &raw_pad : nullptr);
        }
    }
    return p;
}

// the motors run until set again
void Rumble(int port, uint16_t left, uint16_t right) {
    if (app::kGame.rumble) app::kGame.rumble(port, left, right);
    std::lock_guard lock(g_lock);
    if (port >= 0 && port < 4 && g_pads[port]) SDL_RumbleGamepad(g_pads[port], left, right, 0);
}

}  // namespace input
