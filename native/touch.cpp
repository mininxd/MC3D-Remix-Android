// Android native Vulkan 2D touch controls, SVG skin rasterizer (LunaSVG), dynamic 200ms auto-fade,
// FMV hold-anywhere circular skip animation (start.svg), and custom zero-ImGui layout editor.
#include "common/mouse_keyboard.h"

#include <SDL3/SDL.h>
#include <lunasvg.h>
#include <toml++/toml.hpp>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/app.h"
#include "common/online_client.h"
#include "common/aspect.h"
#include "common/keys.h"
#include "common/menu.h"
#include "common/options.h"
#include "common/translations.h"
#include "core/log.h"
#include "game/touch_context.h"
#include "host.h"
#include "vk_driver.h"

namespace input {

namespace {

std::atomic<int> g_dx{0};
std::atomic<int> g_dy{0};
std::atomic<int> g_touch_dx{0};
std::atomic<int> g_touch_dy{0};
std::atomic<uint64_t> g_take_ms{0};
std::atomic<uint64_t> g_capture_ms{0};
std::atomic<bool> g_settle{false};
std::atomic<uint64_t> g_confirm_until{0};
std::atomic<bool> g_menu{false};
std::atomic<bool> g_keyboard{false};
std::atomic<bool> g_touch{true};
std::atomic<bool> g_text{false};
std::atomic<bool> g_text_shown{false};
std::mutex g_chars_lock;
std::u16string g_chars;
constexpr size_t kMaxChars = 64;
std::atomic<int> g_wheel{0};
constexpr uint64_t kPlayMs = 250;
constexpr uint64_t kTapMs = 80;
constexpr uint64_t kCaptureMs = 250;
constexpr int kWheelUp = 0x0E;
constexpr int kWheelDown = 0x0F;
std::atomic<uint64_t> g_wheel_ms[2] = {};
std::array<std::atomic<bool>, 256> g_down{};

uint64_t NowMs() {
    auto since = std::chrono::steady_clock::now().time_since_epoch();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(since).count()) + 1;
}

struct Target {
    Action action;
    int button;
};
constexpr int kHostKey = -2;
constexpr int kWalk = -3;
constexpr int kFirstButtonBit = 8;
constexpr int kStart = 12;
constexpr int kFirstMoveKey = 16;
constexpr int kFirstLookKey = 20;
constexpr int kStickMax = 32767;

constexpr Target kActions[] = {
    {{"move_forward", "MOVE FORWARD", "W"}, 16},
    {{"move_back", "MOVE BACK", "S"}, 17},
    {{"strafe_left", "STRAFE LEFT", "A"}, 18},
    {{"strafe_right", "STRAFE RIGHT", "D"}, 19},
    {{"walk", "WALK", "Alt"}, kWalk},
    {{"crouch", "SPECIAL", "C"}, 14},
    {{"fire", "GAS", "LMB"}, 7},
    {{"aim", "LOOK", "RMB"}, 15},
    {{"melee", "WEIGHT TRANSFER", "V"}, 1},
    {{"reload", "HANDBRAKE", "R"}, 0},
    {{"interact", "NITRO", "F"}, 2},
    {{"grenade", "BRAKE", "G"}, 6},
    {{"weapon_up", "RADIO NEXT", "E,Wheel Up"}, 11},
    {{"weapon_down", "RADIO PREV", "Q,Wheel Down"}, 10},
    {{"suppressor", "LOOK BACK", "T"}, 3},
    {{"firing_mode", "DPAD UP", "X"}, 8},
    {{"health_pack", "DPAD DOWN", "H"}, 9},
    {{"next_track", "FLASH LIGHTS", "N"}, 5},
    {{"back", "MAP", "Tab"}, 13},
    {{"pause", "PAUSE MENU", "Escape"}, 12},
    {{"hide_hud", "TOGGLE HUD", ""}, kHostKey},
    {{"settings_panel", "SETTINGS PANEL", "F10"}, kHostKey},
    {{"look_up", "LOOK UP", "Up"}, 20},
    {{"look_down", "LOOK DOWN", "Down"}, 21},
    {{"look_left", "LOOK LEFT", "Left"}, 22},
    {{"look_right", "LOOK RIGHT", "Right"}, 23},
};
constexpr size_t kCount = std::size(kActions);
constexpr size_t HostAction(std::string_view id) {
    size_t i = 0;
    while (kActions[i].action.id != id) i++;
    return i;
}
constexpr size_t kHudAction = HostAction("hide_hud");

struct Name {
    int vk;
    const char* name;
};
constexpr Name kNames[] = {
    {VK_LBUTTON, "LMB"}, {VK_RBUTTON, "RMB"}, {VK_MBUTTON, "MMB"}, {VK_XBUTTON1, "Mouse4"}, {VK_XBUTTON2, "Mouse5"},
    {kWheelUp, "Wheel Up"}, {kWheelDown, "Wheel Down"},
    {VK_SPACE, "Space"}, {VK_RETURN, "Enter"}, {VK_ESCAPE, "Escape"}, {VK_BACK, "Backspace"}, {VK_TAB, "Tab"},
    {VK_SHIFT, "Shift"}, {VK_CONTROL, "Ctrl"}, {VK_MENU, "Alt"}, {VK_CAPITAL, "CapsLock"},
    {VK_UP, "Up"}, {VK_DOWN, "Down"}, {VK_LEFT, "Left"}, {VK_RIGHT, "Right"},
    {VK_INSERT, "Insert"}, {VK_DELETE, "Delete"}, {VK_HOME, "Home"}, {VK_END, "End"},
    {VK_PRIOR, "PageUp"}, {VK_NEXT, "PageDown"},
    {'A', "A"}, {'B', "B"}, {'C', "C"}, {'D', "D"}, {'E', "E"}, {'F', "F"}, {'G', "G"}, {'H', "H"}, {'I', "I"},
    {'J', "J"}, {'K', "K"}, {'L', "L"}, {'M', "M"}, {'N', "N"}, {'O', "O"}, {'P', "P"}, {'Q', "Q"}, {'R', "R"},
    {'S', "S"}, {'T', "T"}, {'U', "U"}, {'V', "V"}, {'W', "W"}, {'X', "X"}, {'Y', "Y"}, {'Z', "Z"},
    {'0', "0"}, {'1', "1"}, {'2', "2"}, {'3', "3"}, {'4', "4"}, {'5', "5"}, {'6', "6"}, {'7', "7"}, {'8', "8"},
    {'9', "9"},
    {VK_F1, "F1"}, {VK_F2, "F2"}, {VK_F4, "F4"}, {VK_F5, "F5"}, {VK_F6, "F6"}, {VK_F7, "F7"},
    {VK_F8, "F8"}, {VK_F9, "F9"}, {VK_F10, "F10"}, {VK_F11, "F11"}, {VK_F12, "F12"},
    {VK_NUMPAD0, "Numpad0"}, {VK_NUMPAD1, "Numpad1"}, {VK_NUMPAD2, "Numpad2"}, {VK_NUMPAD3, "Numpad3"},
    {VK_NUMPAD4, "Numpad4"}, {VK_NUMPAD5, "Numpad5"}, {VK_NUMPAD6, "Numpad6"}, {VK_NUMPAD7, "Numpad7"},
    {VK_NUMPAD8, "Numpad8"}, {VK_NUMPAD9, "Numpad9"}, {VK_ADD, "NumpadPlus"}, {VK_SUBTRACT, "NumpadMinus"},
    {VK_MULTIPLY, "NumpadStar"}, {VK_DIVIDE, "NumpadSlash"}, {VK_DECIMAL, "NumpadPeriod"},
    {VK_OEM_3, "Backtick"}, {VK_OEM_MINUS, "Minus"}, {VK_OEM_PLUS, "Equals"}, {VK_OEM_4, "LBracket"},
    {VK_OEM_6, "RBracket"}, {VK_OEM_5, "Backslash"}, {VK_OEM_1, "Semicolon"}, {VK_OEM_7, "Quote"},
    {VK_OEM_COMMA, "Comma"}, {VK_OEM_PERIOD, "Period"}, {VK_OEM_2, "Slash"},
};
constexpr int kFixed[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_BACK};

using Binds = std::array<std::vector<int>, kCount>;
std::mutex g_bind_lock;
Binds g_binds;

int Vk(const std::string& name) {
    for (const Name& n : kNames)
        if (strcasecmp(n.name, name.c_str()) == 0) return n.vk;
    return 0;
}

const char* NameOf(int vk) {
    for (const Name& n : kNames)
        if (n.vk == vk) return n.name;
    return nullptr;
}

std::vector<int> Parse(const std::string& list) {
    std::vector<int> out;
    size_t start = 0;
    while (start <= list.size()) {
        size_t comma = list.find(',', start);
        if (comma == std::string::npos) comma = list.size();
        if (int vk = Vk(list.substr(start, comma - start))) out.push_back(vk);
        start = comma + 1;
    }
    return out;
}

std::string Join(const std::vector<int>& vks) {
    std::string s;
    for (int vk : vks) {
        if (!s.empty()) s += ',';
        s += NameOf(vk);
    }
    return s;
}

bool Active() { return host::Foreground() && !app::MenuOpen(); }
bool Wheel(int vk) { return vk == kWheelUp || vk == kWheelDown; }
bool Down(int vk) {
    if (Wheel(vk)) return NowMs() - g_wheel_ms[vk == kWheelDown] < kTapMs;
    return vk > 0 && vk < 256 && g_down[size_t(vk)];
}
bool Mouse(int vk) {
    bool button = vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2;
    return button || Wheel(vk);
}
bool Play() { return NowMs() - g_take_ms < kPlayMs; }
bool GameDown(int vk) { return Down(vk) && !(g_menu && vk == VK_DELETE); }
bool KeyCaptureUp() { return NowMs() - g_capture_ms <= kCaptureMs; }

bool HostKeyBound(size_t action, int vk) {
    if (KeyCaptureUp()) return false;
    std::lock_guard lock(g_bind_lock);
    const auto& b = g_binds[action];
    return std::find(b.begin(), b.end(), vk) != b.end();
}

bool UpdateSettle(const Binds& binds) {
    if (!g_settle) return true;
    for (auto& b : binds)
        for (int vk : b)
            if (Down(vk)) return false;
    for (int vk : kFixed)
        if (Down(vk)) return false;
    g_settle = false;
    return true;
}

struct Held {
    bool used = false;
    bool walk = false;
    int stick[8] = {};
};

Held PressActions(const Binds& binds, bool play, Pad& p) {
    Held held;
    auto pressed = [play](int vk) { return GameDown(vk) && (play || !Wheel(vk)); };
    static bool pause_held;
    static bool pause_backs;
    bool pause = false;
    for (size_t i = 0; i < kCount; i++) {
        int b = kActions[i].button;
        if (b == kHostKey || !std::any_of(binds[i].begin(), binds[i].end(), pressed)) continue;
        held.used = true;
        if (g_text && b != kStart) continue;
        if (b == kWalk) {
            held.walk = true;
        } else if (b >= kFirstLookKey && !play) {
            continue;
        } else if (b >= kFirstMoveKey) {
            held.stick[b - kFirstMoveKey] = 1;
        } else if (b < kFirstButtonBit) {
            p.analog[b] = 0xFF;
        } else if (b == kStart) {
            if (!pause_held) pause_backs = g_menu;
            pause = true;
            if (!pause_backs) p.buttons |= uint16_t(1u << (b - kFirstButtonBit));
            else if (g_menu) p.analog[1] = 0xFF;
        } else {
            p.buttons |= uint16_t(1u << (b - kFirstButtonBit));
        }
    }
    pause_held = pause;
    return held;
}

int VkOf(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return 'A' + (s - SDL_SCANCODE_A);
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + (s - SDL_SCANCODE_1);
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return VK_F1 + (s - SDL_SCANCODE_F1);
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return VK_NUMPAD1 + (s - SDL_SCANCODE_KP_1);
    switch (s) {
        case SDL_SCANCODE_0: return '0';
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return VK_RETURN;
        case SDL_SCANCODE_ESCAPE: return VK_ESCAPE;
        case SDL_SCANCODE_BACKSPACE: return VK_BACK;
        case SDL_SCANCODE_TAB: return VK_TAB;
        case SDL_SCANCODE_SPACE: return VK_SPACE;
        case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return VK_SHIFT;
        case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return VK_CONTROL;
        case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return VK_MENU;
        case SDL_SCANCODE_CAPSLOCK: return VK_CAPITAL;
        case SDL_SCANCODE_UP: return VK_UP;
        case SDL_SCANCODE_DOWN: return VK_DOWN;
        case SDL_SCANCODE_LEFT: return VK_LEFT;
        case SDL_SCANCODE_RIGHT: return VK_RIGHT;
        case SDL_SCANCODE_INSERT: return VK_INSERT;
        case SDL_SCANCODE_DELETE: return VK_DELETE;
        case SDL_SCANCODE_HOME: return VK_HOME;
        case SDL_SCANCODE_END: return VK_END;
        case SDL_SCANCODE_PAGEUP: return VK_PRIOR;
        case SDL_SCANCODE_PAGEDOWN: return VK_NEXT;
        case SDL_SCANCODE_KP_0: return VK_NUMPAD0;
        case SDL_SCANCODE_KP_PLUS: return VK_ADD;
        case SDL_SCANCODE_KP_MINUS: return VK_SUBTRACT;
        case SDL_SCANCODE_KP_MULTIPLY: return VK_MULTIPLY;
        case SDL_SCANCODE_KP_DIVIDE: return VK_DIVIDE;
        case SDL_SCANCODE_KP_PERIOD: return VK_DECIMAL;
        case SDL_SCANCODE_GRAVE: return VK_OEM_3;
        case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
        case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
        case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
        case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
        case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
        case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
        case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
        case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
        case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
        case SDL_SCANCODE_SLASH: return VK_OEM_2;
        default: return 0;
    }
}

int VkOfButton(uint8_t b) {
    switch (b) {
        case SDL_BUTTON_LEFT: return VK_LBUTTON;
        case SDL_BUTTON_RIGHT: return VK_RBUTTON;
        case SDL_BUTTON_MIDDLE: return VK_MBUTTON;
        case SDL_BUTTON_X1: return VK_XBUTTON1;
        case SDL_BUTTON_X2: return VK_XBUTTON2;
        default: return 0;
    }
}

}  // namespace

void ReleaseCursor() { g_settle = true; }

bool TakeMouse(float& dx, float& dy) {
    uint64_t now = NowMs();
    bool stale = now - g_take_ms.exchange(now) >= kPlayMs;
    int x = g_dx.exchange(0), tx = g_touch_dx.exchange(0);
    int y = g_dy.exchange(0), ty = g_touch_dy.exchange(0);
    if ((!x && !y && !tx && !ty) || stale || !Active()) return false;
    const game::Options& o = game::Opt();
    dx = float(x) * o.mouse_sensitivity + float(tx) * o.touch_sensitivity;
    dy = float(y) * o.mouse_sensitivity + float(ty) * o.touch_sensitivity;
    if (o.invert_mouse) dy = -dy;
    return true;
}

void Keyboard(Pad& p) {
    if (!Active()) {
        g_settle = true;
        return;
    }
    Binds binds;
    {
        std::lock_guard lock(g_bind_lock);
        binds = g_binds;
    }
    if (!UpdateSettle(binds)) return;
    bool play = Play();
    bool fixed_down = std::any_of(std::begin(kFixed), std::end(kFixed), Down);
    Held held = PressActions(binds, play, p);
    bool confirm = !play && !g_text && (Down(VK_RETURN) || Down(VK_SPACE));
    if (confirm || NowMs() < g_confirm_until) p.analog[0] = 0xFF;
    if ((!play && !g_text && Down(VK_BACK)) || (g_menu && Down(VK_RBUTTON))) p.analog[1] = 0xFF;
    if (!play) {
        for (int i = 0; i < 4; i++) p.buttons |= uint16_t(Down(kFixed[i]) << i);
    }
    const int* stick = held.stick;
    float speed = held.walk ? float(game::Opt().walk_speed) / 100.0f : 1.0f;
    if (int x = stick[3] - stick[2]) p.lx = int16_t(float(x) * speed * float(kStickMax));
    if (int y = stick[0] - stick[1]) p.ly = int16_t(float(y) * speed * float(kStickMax));
    if (int x = stick[7] - stick[6]) p.rx = int16_t(x * kStickMax);
    if (int y = stick[4] - stick[5]) p.ry = int16_t(y * kStickMax);
    if (fixed_down || held.used) g_keyboard = true;
}

void SeenPad(const Pad& p) {
    constexpr int16_t kStickPushed = 16000;
    constexpr uint8_t kAnalogPushed = 0x20;
    auto pushed = [](int16_t v) { return v > kStickPushed || v < -kStickPushed; };
    auto pressed = [](uint8_t a) { return a > kAnalogPushed; };
    bool analog = std::any_of(std::begin(p.analog), std::end(p.analog), pressed);
    bool sticks = pushed(p.lx) || pushed(p.ly) || pushed(p.rx) || pushed(p.ry);
    if (p.buttons || analog || sticks) g_keyboard = false;
}

void SetMenu(bool menu) { g_menu = menu; }
bool KeyboardActive() { return g_keyboard; }
void TapConfirm() { g_confirm_until = NowMs() + kTapMs; }

void SetTextEntry(bool on) {
    if (g_text.exchange(on) == on) return;
    std::lock_guard lock(g_chars_lock);
    g_chars.clear();
}

void OnChar(unsigned c) {
    if (!g_text || !Active() || c > 0xFFFF) return;
    std::lock_guard lock(g_chars_lock);
    if (g_chars.size() < kMaxChars) g_chars += char16_t(c);
}

std::u16string TakeChars() {
    std::lock_guard lock(g_chars_lock);
    return std::exchange(g_chars, {});
}

int TakeWheel() {
    int w = g_wheel.load();
    while (w && !g_wheel.compare_exchange_weak(w, w > 0 ? w - 1 : w + 1)) {}
    return w > 0 ? 1 : w < 0 ? -1 : 0;
}

const Action* Actions(size_t* count) {
    static const auto list = [] {
        std::array<Action, kCount> a{};
        for (size_t i = 0; i < kCount; i++) a[i] = kActions[i].action;
        return a;
    }();
    *count = kCount;
    return list.data();
}

std::string Binding(size_t action) {
    std::lock_guard lock(g_bind_lock);
    return action < kCount ? Join(g_binds[action]) : std::string();
}

void Bind(size_t action, int vk, int slot) {
    if (action >= kCount || slot < 0 || slot > 1 || (vk && !NameOf(vk))) return;
    if (kActions[action].button == kHostKey && Mouse(vk)) return;
    {
        std::lock_guard lock(g_bind_lock);
        std::vector<int>& keys = g_binds[action];
        int slots[2] = {0, 0};
        for (size_t i = 0; i < keys.size() && i < 2; i++) slots[i] = keys[i];
        if (vk && slots[1 - slot] == vk) slots[1 - slot] = 0;
        slots[slot] = vk;
        keys.clear();
        for (int k : slots) {
            if (k) keys.push_back(k);
        }
        game::Opt().keys[kActions[action].action.id] = Join(keys);
    }
    app::Save();
}

void Unbind(size_t action) {
    if (action >= kCount) return;
    {
        std::lock_guard lock(g_bind_lock);
        g_binds[action].clear();
        game::Opt().keys[kActions[action].action.id].clear();
    }
    app::Save();
}

bool TakeDeletePress() {
    static bool held = false;
    bool down = Down(VK_DELETE);
    bool fresh = down && !held;
    held = down;
    return fresh && Active();
}

void ResetBindings() {
    game::Opt().keys.clear();
    LoadBindings();
    app::Save();
}

void LoadBindings() {
    std::lock_guard lock(g_bind_lock);
    const auto& keys = game::Opt().keys;
    for (size_t i = 0; i < kCount; i++) {
        auto it = keys.find(kActions[i].action.id);
        g_binds[i] = Parse(it != keys.end() ? it->second : kActions[i].action.defaults);
    }
}

std::string ButtonKey(int button) {
    std::lock_guard lock(g_bind_lock);
    for (size_t i = 0; i < kCount; i++) {
        if (kActions[i].button != button || g_binds[i].empty()) continue;
        std::string name = g_binds[i][0] == VK_ESCAPE ? "Esc" : NameOf(g_binds[i][0]);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        return name;
    }
    return {};
}

int PressedKey() {
    g_capture_ms = NowMs();
    for (const Name& n : kNames)
        if (Down(n.vk)) return n.vk;
    return 0;
}

bool HudKey(int vk) { return HostKeyBound(kHudAction, vk); }

}  // namespace input

// ============================================================================
// MC3D Remix Native Vulkan 2D Touch Controls + Custom Zero-ImGui Editor
// ============================================================================
namespace touch {

namespace {

using input::NowMs;

enum class Role : uint8_t {
    None,
    Button,
    AnalogStick,
    RadioSwipe,
    GarageOrbit,
    GaragePinch,
    FmvHold,
    Drag,
    Pinch,
    AutoGasRange,
    ToolbarDrag,
    OpacitySlider,
};

// Controller press targets
enum : int {
    kSteerLeft = -10,
    kSteerRight = -11,
    kBurnout = -12,     // Simultaneous Gas + Handbrake (synced with remapped bindings)
    kSteerStick = -13,  // Progressive NFSU2-style analog steering thumbstick
    kModeSwap = -14,    // NFSU2 top-right button: swap Buttons <-> Analog Stick
    kEditBtn = -15,     // NFSU2 top-right button: open/close Layout Editor
    kQuickChat = -16,   // Online Quick Chat preset picker toggle button
    kAnalogA = 0,
    kAnalogB = 1,
    kAnalogX = 2,
    kAnalogY = 3,
    kAnalogBlack = 4,
    kAnalogWhite = 5,
    kAnalogLT = 6,
    kAnalogRT = 7,
};
constexpr int kBit = 8;  // 8=DUp, 9=DDown, 10=DLeft, 11=DRight, 12=Start, 13=Back, 14=L3, 15=R3

enum class SvgIcon : uint8_t {
    SteerLeft = 0,
    SteerRight,
    Gas,
    Brake,
    Handbrake,
    WeightTransfer,
    Burnout,
    Nitro,
    Turbo,
    Special,
    SpecialZone,
    SpecialAgro,
    SpecialRoar,
    Start,
    Pause,
    Camera,
    Map,
    FlashLights,
    LookBack,
    EditLayout,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    Ok,
    Back,
    Trash,
    CityLeft,
    CityRight,
    BrightMinus,
    BrightPlus,
    Hydraulics,
    Chat,
    Count,
};

constexpr size_t kSvgIconCount = static_cast<size_t>(SvgIcon::Count);

struct SvgSpec {
    const char* file;
    uint32_t cell_w;
    uint32_t cell_h;
};

constexpr SvgSpec kSvgSpecs[kSvgIconCount] = {
    {"steer-left",      192, 192},
    {"steer-right",     192, 192},
    {"gas",             128, 256},
    {"brake",           170, 256},
    {"handbrake",       192, 192},
    {"weight-transfer", 192, 192},
    {"burnout",         192, 192},
    {"nitro",           192, 192},
    {"turbo",           192, 192},
    {"special",         192, 192},
    {"special-zone",    192, 192},
    {"special-agro",    192, 192},
    {"special-roar",    192, 192},
    {"start",           192, 192},
    {"pause",           192, 192},
    {"camera",          192, 192},
    {"map",             192, 192},
    {"flash-lights",    192, 192},
    {"look-back",       192, 192},
    {"layout",          192, 192},
    {"dpad-up",         192, 192},
    {"dpad-down",       192, 192},
    {"dpad-left",       192, 192},
    {"dpad-right",      192, 192},
    {"ok",              284, 120},
    {"back",            284, 120},
    {"trash",           192, 192},
    {"city-left",       192, 192},
    {"city-right",      192, 192},
    {"bright-minus",    192, 192},
    {"bright-plus",     192, 192},
    {"hydraulics",      192, 192},
    {"chat",            192, 192},
};

enum Skin : uint32_t { kOutline = 0, kSkins = 1 };
constexpr const char* kSkinDirs[kSkins] = {"outline"};

enum class When : uint8_t {
    Play,
    PlayCar,
    PlaySteerBtn,
    PlayStick,
    PlayNos,
    PlaySpecial,
    PlayHydraulics,
    PlayOnline,
    AlwaysActive,
    MainMenuOnly,
    MenusAndGarage,
    SaveDelete,
    CityMap,
    GarageColor,
};

struct Button {
    const char* id;
    const char* label;
    SvgIcon icon;
    int press;
    game::GameAction action;  // GameAction::Count = fixed menu control, otherwise synced with MC3D remap
    When when;
    float w_over_h;  // Exact NFSU2 aspect ratios
    bool keep = false;
    bool steer_pair = false;
};

constexpr Button kButtons[] = {
    // Gameplay driving controls (exact NFSU2 sizes + MC3D live remap sync)
    {"steer_left",  "Steer Left",      SvgIcon::SteerLeft,      kSteerLeft,    game::GameAction::SteerAxis,      When::PlaySteerBtn,   1.0f,           true,  true},
    {"steer_right", "Steer Right",     SvgIcon::SteerRight,     kSteerRight,   game::GameAction::SteerAxis,      When::PlaySteerBtn,   1.0f,           true,  true},
    {"steer_stick", "Steer Stick",     SvgIcon::Count,          kSteerStick,   game::GameAction::SteerAxis,      When::PlayStick,      1.0f,           true,  false},
    {"gas",         "Gas",             SvgIcon::Gas,            kAnalogRT,     game::GameAction::Gas,            When::Play,           84.0f / 156.0f, true,  false},
    {"brake",       "Brake",           SvgIcon::Brake,          kAnalogLT,     game::GameAction::Brake,          When::Play,           84.0f / 108.0f, true,  false},
    {"handbrake",   "Handbrake",       SvgIcon::Handbrake,      kAnalogA,      game::GameAction::Handbrake,      When::Play,           1.0f,           false, false},
    {"weight_xfer", "Weight Transfer", SvgIcon::WeightTransfer, kAnalogB,      game::GameAction::WeightTransfer, When::PlayCar,        1.0f,           false, false},
    {"burnout",     "Burnout",         SvgIcon::Burnout,        kBurnout,      game::GameAction::Count,          When::Play,           1.0f,           false, false},
    {"nitro",       "Nitro / Turbo",   SvgIcon::Nitro,          kAnalogX,      game::GameAction::Nitro,          When::PlayNos,        1.0f,           false, false},
    {"special",     "Special",         SvgIcon::Special,        kBit + 6,      game::GameAction::Special,        When::PlaySpecial,    1.0f,           false, false},
    {"pause",       "Pause",           SvgIcon::Pause,          kBit + 4,      game::GameAction::Pause,          When::Play,           1.0f,           true,  false},
    {"camera",      "Camera",          SvgIcon::Camera,         kAnalogBlack,  game::GameAction::Camera,         When::Play,           1.0f,           false, false},
    {"map",         "Map",             SvgIcon::Map,            kBit + 5,      game::GameAction::Map,            When::Play,           1.0f,           false, false},
    {"flash",       "Flash",           SvgIcon::FlashLights,    kAnalogWhite,  game::GameAction::FlashLights,    When::Play,           1.0f,           false, false},
    {"look_back",   "Look Back",       SvgIcon::LookBack,       kAnalogY,      game::GameAction::LookBack,       When::Play,           1.0f,           false, false},

    // NFSU2 top-right quick utility buttons (Mode Swap: Arrows <-> Analog, Edit: Floating Layout Card)
    {"steer_mode",  "Steer Mode",      SvgIcon::Count,          kModeSwap,     game::GameAction::Count,          When::AlwaysActive,   1.0f,           false, false},
    {"edit_layout", "Layout Settings", SvgIcon::EditLayout,     kEditBtn,      game::GameAction::Count,          When::AlwaysActive,   1.0f,           true,  false},

    // Menu & Garage minimal navigation controls (exact NFSU2 52dp D-Pad + 114x48dp wide pill OK/Back)
    {"dpad_up",     "D-Pad Up",        SvgIcon::DpadUp,         kBit + 0,      game::GameAction::Count,          When::MenusAndGarage, 1.0f,           true,  false},
    {"dpad_down",   "D-Pad Down",      SvgIcon::DpadDown,       kBit + 1,      game::GameAction::Count,          When::MenusAndGarage, 1.0f,           true,  false},
    {"dpad_left",   "D-Pad Left",      SvgIcon::DpadLeft,       kBit + 2,      game::GameAction::Count,          When::MenusAndGarage, 1.0f,           true,  false},
    {"dpad_right",  "D-Pad Right",     SvgIcon::DpadRight,      kBit + 3,      game::GameAction::Count,          When::MenusAndGarage, 1.0f,           true,  false},
    {"ok",          "OK",              SvgIcon::Ok,             kAnalogA,      game::GameAction::Count,          When::MenusAndGarage, 2.375f,         true,  false},
    {"back",        "Back",            SvgIcon::Back,           kAnalogB,      game::GameAction::Count,          When::MenusAndGarage, 2.375f,         true,  false},
    {"delete_save", "Delete Save",     SvgIcon::Trash,          kAnalogY,      game::GameAction::Count,          When::SaveDelete,     1.0f,           false, false},
    {"city_left",    "Prev City",      SvgIcon::CityLeft,       kAnalogLT,     game::GameAction::Count,          When::CityMap,        1.0f,           false, false},
    {"city_right",   "Next City",      SvgIcon::CityRight,      kAnalogRT,     game::GameAction::Count,          When::CityMap,        1.0f,           false, false},
    {"bright_minus", "Brightness -",   SvgIcon::BrightMinus,    kAnalogWhite,  game::GameAction::Count,          When::GarageColor,    1.0f,           false, false},
    {"bright_plus",  "Brightness +",   SvgIcon::BrightPlus,     kAnalogBlack,  game::GameAction::Count,          When::GarageColor,    1.0f,           false, false},
    {"hydraulics",   "Hydraulics",     SvgIcon::Hydraulics,     kBit + 1,      game::GameAction::Hydraulics,     When::PlayHydraulics, 1.0f,           false, false},
    {"quick_chat",   "Quick Chat",     SvgIcon::Chat,           kQuickChat,    game::GameAction::Count,          When::PlayOnline,     1.0f,           false, false},
};

constexpr size_t kButtonCount = std::size(kButtons);
constexpr size_t kIdxSteerLeft = 0;
constexpr size_t kIdxSteerRight = 1;
constexpr size_t kIdxSteerStick = 2;
constexpr size_t kIdxGas = 3;
constexpr size_t kIdxBrake = 4;
constexpr size_t kIdxHandbrake = 5;
constexpr size_t kIdxWeightTransfer = 6;
constexpr size_t kIdxBurnout = 7;
constexpr size_t kIdxNitro = 8;
constexpr size_t kIdxSpecial = 9;
constexpr size_t kIdxPause = 10;
constexpr size_t kIdxCamera = 11;
constexpr size_t kIdxMap = 12;
constexpr size_t kIdxFlash = 13;
constexpr size_t kIdxLookBack = 14;
constexpr size_t kIdxModeSwap = 15;
constexpr size_t kIdxEditBtn = 16;
constexpr size_t kIdxDpadUp = 17;
constexpr size_t kIdxDpadDown = 18;
constexpr size_t kIdxDpadLeft = 19;
constexpr size_t kIdxDpadRight = 20;
constexpr size_t kIdxOk = 21;
constexpr size_t kIdxBack = 22;
constexpr size_t kIdxDeleteSave = 23;
constexpr size_t kIdxCityLeft = 24;
constexpr size_t kIdxCityRight = 25;
constexpr size_t kIdxBrightMinus = 26;
constexpr size_t kIdxBrightPlus = 27;
constexpr size_t kIdxHydraulics = 28;
constexpr size_t kIdxQuickChat = 29;

// Screen-percentage placement:
//   x, y in [0..1] screen shares
//   r = half-height as share of screen height (drawn H = 2*r*scale*ScreenH, W = H * w_over_h)
struct Place {
    float x = 0.5f, y = 0.5f, r = 0.07f;
    bool hidden = false;
};
using Layout = std::array<Place, kButtonCount>;

constexpr float kDefaultOpacity = 0.50f;

// Exact NFSU2 RacingControlsView virtual-dp scale (~820..880dp wide x ~375..460dp tall on mobile landscape)
float UiScale(float screen_w, float screen_h) {
    return std::max(0.5f, std::min(screen_w / 820.0f, screen_h / 375.0f));
}

// Default touch layout baked directly from tuned adjustable.cfg + new Save Delete & City Map arrows
Layout ComputeDefaultLayout(float, float) {
    Layout L{};
    L[kIdxSteerLeft]      = {0.1250f, 0.7000f, 0.1120f, false};
    L[kIdxSteerRight]     = {0.2750f, 0.7000f, 0.1120f, false};
    L[kIdxSteerStick]     = {0.2000f, 0.7000f, 0.1696f, false};
    L[kIdxGas]            = {0.9250f, 0.7000f, 0.2288f, false};
    L[kIdxBrake]          = {0.8250f, 0.8000f, 0.1309f, false};
    L[kIdxHandbrake]      = {0.8250f, 0.5500f, 0.0936f, false};
    L[kIdxWeightTransfer] = {0.2750f, 0.3250f, 0.0936f, false};
    L[kIdxBurnout]        = {0.9250f, 0.3250f, 0.0994f, false};
    L[kIdxNitro]          = {0.7389f, 0.8500f, 0.0938f, false};
    L[kIdxSpecial]        = {0.8250f, 0.3250f, 0.0937f, false};
    L[kIdxPause]          = {0.0500f, 0.0750f, 0.0645f, false};
    L[kIdxCamera]         = {0.1250f, 0.0750f, 0.0646f, false};
    L[kIdxMap]            = {0.2000f, 0.0750f, 0.0645f, false};
    L[kIdxFlash]          = {0.3750f, 0.8250f, 0.0587f, false};
    L[kIdxLookBack]       = {0.2750f, 0.0750f, 0.0646f, false};
    L[kIdxModeSwap]       = {0.8750f, 0.0750f, 0.0587f, false};
    L[kIdxEditBtn]        = {0.9500f, 0.0750f, 0.0710f, false};
    L[kIdxDpadUp]         = {0.1750f, 0.5750f, 0.1015f, false};
    L[kIdxDpadDown]       = {0.1750f, 0.8827f, 0.1015f, false};
    L[kIdxDpadLeft]       = {0.1030f, 0.7227f, 0.1015f, false};
    L[kIdxDpadRight]      = {0.2500f, 0.7227f, 0.1015f, false};
    L[kIdxOk]             = {0.8750f, 0.8250f, 0.0774f, false};
    L[kIdxBack]           = {0.8750f, 0.6250f, 0.0774f, false};
    L[kIdxDeleteSave]     = {0.7450f, 0.8250f, 0.0920f, false};
    L[kIdxCityLeft]       = {0.0850f, 0.1450f, 0.0920f, false};
    L[kIdxCityRight]      = {0.1900f, 0.1450f, 0.0920f, false};
    L[kIdxBrightMinus]    = {0.3500f, 0.6250f, 0.0657f, false};
    L[kIdxBrightPlus]     = {0.3500f, 0.8250f, 0.0657f, false};
    L[kIdxHydraulics]     = {0.3750f, 0.6750f, 0.0645f, false};
    L[kIdxQuickChat]      = {0.3500f, 0.0750f, 0.0645f, false};
    return L;
}

constexpr float kFadeMs = 200.0f;         // 200ms dynamic fade-out on controller / fade-in on touch
constexpr uint64_t kBackTapMs = 120;
constexpr uint64_t kPulseMs = 105;
constexpr uint64_t kToastMs = 800;
constexpr float kFmvHoldSkipMs = 850.0f;  // Hold anywhere 850ms during FMV to fill ring & skip
constexpr uint64_t kFmvSkipPulseMs = 180;

struct Finger {
    SDL_FingerID id = 0;
    Role role = Role::None;
    size_t button = 0;
    float x0 = 0, y0 = 0;
    float x = 0, y = 0;
    float last_x = 0, last_y = 0;
    uint64_t down_ms = 0;
    uint64_t last_move_ms = 0;
    bool swipe_fired = false;
    bool from_gas = false;
    bool gas_drag_up = false;
    bool gas_armed = false;
    uint64_t gas_arm_ms = 0;
    bool started_loading = false;
    float notch_x = 0;
    float notch_y = 0;
};

std::mutex g_lock;
std::vector<Finger> g_fingers;
bool g_pressed[kButtonCount] = {};
std::atomic<uint64_t> g_back_until{0};

// Smooth 200ms dynamic auto-fade state (under g_lock)
float g_fade_target = 1.0f;
float g_fade_from = 1.0f;
uint64_t g_fade_start_ms = 0;

// Radio swipe & Garage vertical swipe short pulses
uint64_t g_pulse_until[4] = {};  // 0=DUp, 1=DDown, 2=DLeft, 3=DRight
uint64_t g_radio_toast_until = 0;
int g_radio_toast_dir = 0;

// FMV hold-anywhere skip animation state (under g_lock)
float g_fmv_progress = 0.0f;
uint64_t g_fmv_last_ms = 0;
uint64_t g_fmv_skip_pulse_until = 0;
bool g_fmv_skip_fired = false;

// Map button hold-to-open-Full-Map (Back button) animated progress ring state (under g_lock)
constexpr float kMapHoldFullMs = 450.0f;
constexpr uint64_t kMapPulseMs = 150;
float g_map_hold_progress = 0.0f;
uint64_t g_map_hold_last_ms = 0;
uint64_t g_map_tap_pulse_until = 0;
uint64_t g_map_full_pulse_until = 0;
bool g_map_hold_fired = false;
bool g_map_was_down = false;

// First-time mobile interactive spotlight & gesture hints (persisted in Opt().tutorial_seen, resettable via "Reset hint")
enum class TutKind : uint8_t { None = 0, Turbo = 1, Special = 2, Flash = 3, Launch = 4 };
constexpr uint32_t kTutBitTurbo = 1u << 0;
constexpr uint32_t kTutBitSpecial = 1u << 1;
constexpr uint32_t kTutBitFlash = 1u << 2;
constexpr uint32_t kTutBitLaunch = 1u << 3;
constexpr uint32_t kTutBitGarage = 1u << 4;
constexpr uint32_t kTutBitCityMap = 1u << 6;
constexpr uint32_t kTutBitBikeSteer = 1u << 7;
TutKind g_tut_active = TutKind::None;
TutKind g_tut_visual = TutKind::None;
TutKind g_tut_fire_kind = TutKind::None;
float g_tut_dim = 0.0f;
float g_garage_hint_alpha = 0.0f;
float g_city_hint_alpha = 0.0f;
uint64_t g_city_hint_start_ms = 0;
float g_bike_hint_alpha = 0.0f;
uint64_t g_bike_hint_start_ms = 0;
uint64_t g_bike_hint_combo_ms = 0;
uint64_t g_tut_last_ms = 0;
uint64_t g_tut_started_ms = 0;
uint64_t g_tut_cooldown_until = 0;
uint64_t g_tut_fire_pulse_until = 0;
std::atomic<bool> g_tut_save_pending{false};

size_t TutTargetIdx(TutKind k) {
    switch (k) {
        case TutKind::Turbo:   return kIdxNitro;
        case TutKind::Special: return kIdxSpecial;
        case TutKind::Flash:   return kIdxFlash;
        case TutKind::Launch:  return game::Opt().auto_burnout ? kIdxGas : kIdxBurnout;
        default:               return kButtonCount;
    }
}

uint32_t TutBitOf(TutKind k) {
    switch (k) {
        case TutKind::Turbo:   return kTutBitTurbo;
        case TutKind::Special: return kTutBitSpecial;
        case TutKind::Flash:   return kTutBitFlash;
        case TutKind::Launch:  return kTutBitLaunch;
        default:               return 0u;
    }
}

bool TutUsesSlowMo(TutKind k) {
    return k == TutKind::Turbo || k == TutKind::Special || k == TutKind::Flash;
}

// Analog steering stick & Garage 1-finger orbit state (under g_lock)
bool g_analog_stick = false;
bool g_controls_hidden = false;
bool g_edit_moved = false;
bool g_auto_gas = false;
uint64_t g_auto_gas_brake_start_ms = 0;
constexpr uint64_t kAutoGasBrakeCancelMs = 200u;
bool g_auto_gas_editing_drag = false;
constexpr float kMinAutoGasDist = 0.06f;
constexpr float kMaxAutoGasDist = 0.45f;
constexpr float kDefaultAutoGasDist = 0.147f;
float g_auto_gas_dist = kDefaultAutoGasDist;
float g_before_auto_gas_dist = kDefaultAutoGasDist;
bool g_burnout_fast_hidden = false;
constexpr float kBurnoutHideSpeedKmh = 25.0f;
constexpr float kBurnoutShowSpeedKmh = 15.0f;

void ClearAutoGasLocked() {
    g_auto_gas = false;
    g_auto_gas_brake_start_ms = 0;
}
char g_mode_toast[64] = {};
uint64_t g_mode_toast_until = 0;
float g_stick_raw_x = 0.0f;
float g_stick_raw_y = 0.0f;
float g_stick_x = 0.0f;
float g_stick_y = 0.0f;
// Native direct-touch Garage orbit fling inertia & 2-finger pinch zoom state (under g_lock)
float g_orbit_vel_yaw = 0.0f;
float g_orbit_vel_pitch = 0.0f;
uint64_t g_orbit_last_ms = 0;
float g_garage_pinch_dist = 0.0f;

Layout g_layout{};
uint32_t g_skin = kOutline;
float g_opacity = kDefaultOpacity;
float g_scale = 1.0f;
bool g_loaded = false;
float g_layout_w = 1920.0f, g_layout_h = 1080.0f;

std::atomic<bool> g_editing{false};
std::atomic<bool> g_advanced_open{false};
int g_adv_tab = 0;             // 0=Driver, 1=Status (nfsu2.xyz sidebar nav)
int g_adv_focus = 2;           // 0=System, 1=Custom, 2=Import .zip, 3=Delete, 4=Apply & Restart, 5=Close
int g_adv_pressed = -1;        // -1=none, 0..5=controls, 6=tab Driver, 7=tab Status, 8=backdrop
uint64_t g_adv_opened_ms = 0;
uint16_t g_adv_prev_pad_buttons = 0;
bool g_adv_prev_pad_a = true;
bool g_adv_prev_pad_b = true;
bool g_adv_prev_stick_up = false;
bool g_adv_prev_stick_down = false;

enum class AdvAction {
    None = 0,
    SelectSystem,
    SelectCustom,
    PickZip,
    ClearDriver,
    ApplyRestart,
    Close,
    TabDriver,
    TabStatus,
};

AdvAction g_adv_deferred_action = AdvAction::None;

struct AdvRect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool Contains(float x, float y) const { return x >= x0 && x <= x1 && y >= y0 && y <= y1; }
    float W() const { return x1 - x0; }
    float H() const { return y1 - y0; }
    float Cx() const { return (x0 + x1) * 0.5f; }
    float Cy() const { return (y0 + y1) * 0.5f; }
};

// nfsu2.xyz-inspired matte obsidian mobile layout:
// Full-width top header frame (#171717) + left sidebar nav panel (#262626) + right settings panel (#262626)
// with crisp horizontal .set rows, #121212 bordered controls, and #c8f088 lime active accents.
struct AdvLayout {
    AdvRect root;
    AdvRect top_bar;
    AdvRect side_panel;
    AdvRect main_panel;
    AdvRect tab[2];      // 0=Driver, 1=Status
    AdvRect row[3];      // Driver tab setting rows (Mode, Package, Apply)
    AdvRect seg_track;
    AdvRect btn[6];      // 0=System, 1=Custom, 2=Import .zip, 3=Delete, 4=Apply & Restart, 5=Close
    float pad = 0.0f;
    float gap = 0.0f;
};

AdvLayout ComputeAdvancedLayout(float w, float h) {
    AdvLayout L{};
    const float rw = std::clamp(w * 0.90f, 560.0f, std::min(w - 28.0f, 1184.0f));
    const float rh = std::clamp(h * 0.86f, 360.0f, std::min(h - 24.0f, 680.0f));
    L.root = {(w - rw) * 0.5f, (h - rh) * 0.5f, (w + rw) * 0.5f, (h + rh) * 0.5f};
    L.pad = std::clamp(rh * 0.036f, 14.0f, 24.0f);
    L.gap = std::clamp(rh * 0.028f, 12.0f, 20.0f);

    // 1. Top Header Frame (.top)
    const float top_h = std::clamp(rh * 0.165f, 58.0f, 88.0f);
    L.top_bar = {L.root.x0, L.root.y0, L.root.x1, L.root.y0 + top_h};

    const float close_h = std::clamp(top_h * 0.56f, 38.0f, 48.0f);
    const float close_w = std::clamp(rw * 0.115f, 84.0f, 116.0f);
    L.btn[5] = {L.top_bar.x1 - L.pad - close_w,
                L.top_bar.Cy() - close_h * 0.5f,
                L.top_bar.x1 - L.pad,
                L.top_bar.Cy() + close_h * 0.5f};

    // 2. Two-column body below top bar: .side (25%) + .content (75%)
    const float body_y0 = L.top_bar.y1 + L.gap;
    const float body_y1 = L.root.y1;
    const float side_w = std::clamp(rw * 0.25f, 148.0f, 276.0f);
    L.side_panel = {L.root.x0, body_y0, L.root.x0 + side_w, body_y1};
    L.main_panel = {L.side_panel.x1 + L.gap, body_y0, L.root.x1, body_y1};

    // Sidebar .nav-item tabs
    const float np = std::clamp(L.pad * 0.55f, 8.0f, 14.0f);
    const float tab_h = std::clamp((body_y1 - body_y0) * 0.145f, 44.0f, 58.0f);
    L.tab[0] = {L.side_panel.x0 + np, L.side_panel.y0 + np, L.side_panel.x1 - np, L.side_panel.y0 + np + tab_h};
    L.tab[1] = {L.side_panel.x0 + np, L.tab[0].y1 + 6.0f, L.side_panel.x1 - np, L.tab[0].y1 + 6.0f + tab_h};

    // Main panel (.panel) inner area + 3 crisp horizontal .set rows for Driver tab
    const float mx0 = L.main_panel.x0 + L.pad;
    const float mx1 = L.main_panel.x1 - L.pad;
    const float mw = mx1 - mx0;
    const float head_h = std::clamp(L.main_panel.H() * 0.17f, 48.0f, 72.0f);
    const float rows_y0 = L.main_panel.y0 + L.pad * 0.75f + head_h;
    const float rows_y1 = L.main_panel.y1 - L.pad * 0.75f;
    const float row_h = (rows_y1 - rows_y0) / 3.0f;

    for (int i = 0; i < 3; ++i) {
        L.row[i] = {mx0, rows_y0 + row_h * float(i), mx1, rows_y0 + row_h * float(i + 1)};
    }

    const float ctl_h = std::clamp(row_h * 0.52f, 40.0f, 54.0f);
    // Row 0: Segmented .game-switch [ System | Custom ] on right
    const float seg_w = std::clamp(mw * 0.44f, 200.0f, 320.0f);
    L.seg_track = {mx1 - seg_w, L.row[0].Cy() - ctl_h * 0.5f, mx1, L.row[0].Cy() + ctl_h * 0.5f};
    const float sp = 4.0f;
    const float pill_w = (seg_w - sp * 3.0f) * 0.5f;
    L.btn[0] = {L.seg_track.x0 + sp, L.seg_track.y0 + sp, L.seg_track.x0 + sp + pill_w, L.seg_track.y1 - sp};
    L.btn[1] = {L.btn[0].x1 + sp, L.seg_track.y0 + sp, L.seg_track.x1 - sp, L.seg_track.y1 - sp};

    // Row 1: [ Import .zip ] + [ Delete ] buttons on right
    const float del_w = std::clamp(mw * 0.17f, 84.0f, 124.0f);
    const float imp_w = std::clamp(mw * 0.25f, 122.0f, 186.0f);
    const float bgap = 10.0f;
    L.btn[3] = {mx1 - del_w, L.row[1].Cy() - ctl_h * 0.5f, mx1, L.row[1].Cy() + ctl_h * 0.5f};
    L.btn[2] = {L.btn[3].x0 - bgap - imp_w, L.row[1].Cy() - ctl_h * 0.5f, L.btn[3].x0 - bgap, L.row[1].Cy() + ctl_h * 0.5f};

    // Row 2: [ Apply & Restart ] button on right
    const float app_w = std::clamp(mw * 0.44f, 190.0f, 320.0f);
    L.btn[4] = {mx1 - app_w, L.row[2].Cy() - ctl_h * 0.5f, mx1, L.row[2].Cy() + ctl_h * 0.5f};
    return L;
}

int HitAdvancedTarget(const AdvLayout& L, float x, float y) {
    if (L.btn[5].Contains(x, y)) return 5;  // Close button in top header
    if (L.tab[0].Contains(x, y)) return 6;  // Sidebar tab: Driver
    if (L.tab[1].Contains(x, y)) return 7;  // Sidebar tab: Status
    if (g_adv_tab == 0) {
        for (int i = 0; i < 5; ++i) {
            if (L.btn[i].Contains(x, y)) return i;
        }
    }
    if (!L.root.Contains(x, y)) return 8;  // Outside backdrop closes overlay
    return -1;
}

AdvAction ResolveAdvancedButtonAction(int target, const vkdrv::DriverRuntimeStatus& st) {
    if (target == 0) return AdvAction::SelectSystem;
    if (target == 1) return AdvAction::SelectCustom;
    if (target == 2) return AdvAction::PickZip;
    if (target == 3) {
        return st.pending_cfg.HasPackage() ? AdvAction::ClearDriver : AdvAction::None;
    }
    if (target == 4) return AdvAction::ApplyRestart;
    if (target == 5 || target == 8) return AdvAction::Close;
    if (target == 6) return AdvAction::TabDriver;
    if (target == 7) return AdvAction::TabStatus;
    return AdvAction::None;
}

void ExecuteAdvancedAction(AdvAction act) {
    switch (act) {
        case AdvAction::SelectSystem:
            vkdrv::SetPendingUseCustom(false);
            break;
        case AdvAction::SelectCustom:
            vkdrv::SetPendingUseCustom(true);
            break;
        case AdvAction::PickZip:
            host::PickCustomDriverZip();
            break;
        case AdvAction::ClearDriver:
            vkdrv::ClearCustomDriver();
            break;
        case AdvAction::ApplyRestart:
            vkdrv::SavePendingConfig();
            vkdrv::FlushDriverLog();
            host::RestartAppForDriver();
            break;
        case AdvAction::Close:
            host::CloseAdvancedOptions();
            break;
        case AdvAction::TabDriver:
            g_adv_tab = 0;
            break;
        case AdvAction::TabStatus:
            g_adv_tab = 1;
            break;
        default:
            break;
    }
}
bool g_edit_menu_tab = false;  // false = Gameplay controls, true = Menu controls
bool g_snap_grid = true;       // #7 QoL: Snap-to-grid + magnetic partner/symmetry alignment
float g_guide_x = -1.0f;       // Active magnetic vertical alignment guide (0..1, <0 hidden)
float g_guide_y = -1.0f;       // Active magnetic horizontal alignment guide (0..1, <0 hidden)
float g_guide_mirror_x = -1.0f;// Active mirror symmetry partner guide (0..1, <0 hidden)
float g_bar_cx = 0.50f;        // Draggable NFSU2-style editor card center X (0..1)
float g_bar_top = 0.032f;      // Draggable NFSU2-style editor card top Y (0..1)
bool g_bar_dragging = false;   // Highlights card border in NFSU2 lime while dragging
bool g_opacity_dragging = false;  // Highlights opacity slider while dragging
Layout g_before{};
float g_before_opacity = kDefaultOpacity;
int g_selected = -1;

// Atlas UV rects for SVG icons + anti-aliased proportional Roboto font glyphs (ASCII 32..126)
struct AtlasUv {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    bool valid = false;
};
struct GlyphUv {
    float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    float xoff = 0, yoff = 0;  // normalized to raster pixel height
    float w = 0, h = 0;        // normalized to raster pixel height
    float adv = 0.28f;         // normalized advance width
    bool valid = false;
};
AtlasUv g_atlas_uv[kSkins][kSvgIconCount]{};
AtlasUv g_online_player_arrow_uv{};
GlyphUv g_font_uv[95]{};  // ASCII 32..126
float g_font_cap_center = 0.36f;  // baseline offset from vertical center (fraction of line_h)
std::atomic<bool> g_skin_ready{false};

float Width() {
    int w, h;
    host::WindowPixels(w, h);
    return float(std::max(w, 1));
}
float Height() {
    int w, h;
    host::WindowPixels(w, h);
    return float(std::max(h, 1));
}

float CurrentFadeAlphaLocked(uint64_t now) {
    if (g_editing) return 1.0f;
    if (g_fade_start_ms == 0 || now <= g_fade_start_ms) return g_fade_target;
    float t = float(now - g_fade_start_ms) / kFadeMs;
    if (t >= 1.0f) return g_fade_target;
    float ease = t * (2.0f - t);
    return std::clamp(g_fade_from + (g_fade_target - g_fade_from) * ease, 0.0f, 1.0f);
}

void StartFadeLocked(float target, uint64_t now) {
    if (target <= 0.0f) ClearAutoGasLocked();
    if (std::fabs(g_fade_target - target) < 0.01f) return;
    g_fade_from = CurrentFadeAlphaLocked(now);
    g_fade_target = target;
    g_fade_start_ms = now;
}

std::filesystem::path LayoutFile() { return app::ExeDir() / "adjustable.cfg"; }
std::filesystem::path LegacyLayoutFile() { return app::ExeDir() / "layout.toml"; }

std::string TrimCfg(std::string_view sv) {
    size_t a = 0;
    while (a < sv.size() && std::isspace(static_cast<unsigned char>(sv[a]))) ++a;
    size_t b = sv.size();
    while (b > a && std::isspace(static_cast<unsigned char>(sv[b - 1]))) --b;
    return std::string(sv.substr(a, b - a));
}

bool ParseBoolCfg(const std::string& v) {
    return v == "1" || v == "true" || v == "TRUE" || v == "yes" || v == "YES";
}

bool ParseAdjustableCfg(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) return false;

    int version = 6;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = TrimCfg(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == ';' ||
            (trimmed.size() >= 2 && trimmed[0] == '/' && trimmed[1] == '/')) {
            continue;
        }
        const size_t eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = TrimCfg(std::string_view(trimmed).substr(0, eq));
        const std::string val = TrimCfg(std::string_view(trimmed).substr(eq + 1));
        if (key.empty() || val.empty()) continue;

        try {
            if (key == "layout_version") {
                version = std::stoi(val);
            } else if (key == "opacity") {
                g_opacity = std::clamp(std::stof(val), 0.10f, 1.0f);
            } else if (key == "scale") {
                g_scale = std::clamp(std::stof(val), 0.5f, 1.5f);
            } else if (key == "analog_stick") {
                g_analog_stick = ParseBoolCfg(val);
            } else if (key == "controls_hidden") {
                g_controls_hidden = ParseBoolCfg(val);
            } else if (key == "auto_gas_dist") {
                g_auto_gas_dist = std::clamp(std::stof(val), kMinAutoGasDist, kMaxAutoGasDist);
            } else if (key.rfind("control.", 0) == 0 && version >= 6) {
                const std::string id = key.substr(8);
                for (size_t i = 0; i < kButtonCount; ++i) {
                    if (id != kButtons[i].id) continue;
                    float px = g_layout[i].x;
                    float py = g_layout[i].y;
                    float pr = g_layout[i].r;
                    int ph = g_layout[i].hidden ? 1 : 0;
                    const int n = std::sscanf(val.c_str(), "%f , %f , %f , %d", &px, &py, &pr, &ph);
                    if (n >= 3 && std::isfinite(px) && std::isfinite(py) && std::isfinite(pr)) {
                        Place& pl = g_layout[i];
                        pl.x = std::clamp(px, 0.02f, 0.98f);
                        pl.y = std::clamp(py, 0.04f, 0.96f);
                        pl.r = std::clamp(pr, 0.03f, 0.28f);
                        if (n >= 4) pl.hidden = (ph != 0) && !kButtons[i].keep;
                    }
                    break;
                }
            }
        } catch (...) {
        }
    }
    return true;
}

void SaveLayout() {
    const auto path = LayoutFile();
    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        LOGW("touch: failed to write %s", path.c_str());
        return;
    }

    char buf[256];
    out << "# MC3D Remix Touch Control Positions (adjustable.cfg)\n";
    out << "# Auto-saved when you tap SAVE in Layout Settings.\n";
    out << "# Format: control.<id> = <x>, <y>, <r>, <hidden:0|1>\n";
    out << "#   x = horizontal center (0.02..0.98 of screen width)\n";
    out << "#   y = vertical center   (0.04..0.96 of screen height)\n";
    out << "#   r = half-height size  (0.03..0.28 of screen height)\n\n";

    std::snprintf(buf, sizeof(buf),
                  "layout_version = 6\n"
                  "screen_w = %d\n"
                  "screen_h = %d\n"
                  "opacity = %.2f\n"
                  "scale = %.2f\n"
                  "analog_stick = %d\n"
                  "controls_hidden = %d\n"
                  "auto_gas_dist = %.3f\n\n",
                  int(std::lround(Width())), int(std::lround(Height())),
                  double(g_opacity), double(g_scale),
                  g_analog_stick ? 1 : 0, g_controls_hidden ? 1 : 0,
                  double(g_auto_gas_dist));
    out << buf;

    out << "# Touch Controls\n";
    for (size_t i = 0; i < kButtonCount; ++i) {
        const Place& p = g_layout[i];
        std::snprintf(buf, sizeof(buf), "control.%s = %.4f, %.4f, %.4f, %d\n",
                      kButtons[i].id, double(p.x), double(p.y), double(p.r), p.hidden ? 1 : 0);
        out << buf;
    }
    out.flush();
    LOGI("[OK] touch: saved adjustable.cfg (%s)", path.c_str());
}

void LoadLayout() {
    g_loaded = true;
    g_layout_w = Width();
    g_layout_h = Height();
    g_layout = ComputeDefaultLayout(g_layout_w, g_layout_h);

    if (ParseAdjustableCfg(LayoutFile())) {
        LOGI("[OK] touch: loaded adjustable.cfg (%s)", LayoutFile().c_str());
        return;
    }

    // One-time migration from legacy layout.toml if present
    try {
        std::error_code ec;
        if (std::filesystem::exists(LegacyLayoutFile(), ec)) {
            toml::table t = toml::parse_file(LegacyLayoutFile().string());
            g_opacity = std::clamp(float(t["opacity"].value_or(double(g_opacity))), 0.10f, 1.0f);
            g_scale = std::clamp(float(t["scale"].value_or(double(g_scale))), 0.5f, 1.5f);
            g_analog_stick = t["analog_stick"].value_or(false);
            g_controls_hidden = t["controls_hidden"].value_or(false);
            if (t["layout_version"].value_or(0) >= 6) {
                for (size_t i = 0; i < kButtonCount; i++) {
                    const toml::table* p = t["controls"][kButtons[i].id].as_table();
                    if (!p) continue;
                    Place& pl = g_layout[i];
                    pl.x = std::clamp(float((*p)["x"].value_or(double(pl.x))), 0.02f, 0.98f);
                    pl.y = std::clamp(float((*p)["y"].value_or(double(pl.y))), 0.04f, 0.96f);
                    pl.r = std::clamp(float((*p)["r"].value_or(double(pl.r))), 0.03f, 0.28f);
                    pl.hidden = (*p)["hidden"].value_or(pl.hidden) && !kButtons[i].keep;
                }
            }
        }
    } catch (...) {
    }

    // Always materialize adjustable.cfg inside the game folder on first boot
    SaveLayout();
}

void EnsureLayout() {
    if (!g_loaded) LoadLayout();
}

game::UiContext CurrentUiContext() {
    return static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed));
}

bool IsMenuLike(game::UiContext ctx) {
    return ctx == game::UiContext::MainMenu || ctx == game::UiContext::Garage;
}

// The in-game pause menu reuses the Garage 1-finger orbit / 2-finger pinch pipeline; the deltas are
// consumed by mcCamMgr::UpdatePauseCamera (sub_002C5C80) instead of mcGarage::UpdateCameraOrbit.
bool IsOrbitContext(game::UiContext ctx) {
    return ctx == game::UiContext::Garage ||
           (ctx == game::UiContext::MainMenu && game::Telemetry().in_game_pause.load(std::memory_order_relaxed));
}

bool IsGameplayButton(When w) {
    return w == When::Play || w == When::PlayCar || w == When::PlaySteerBtn || w == When::PlayStick ||
           w == When::PlayNos || w == When::PlaySpecial || w == When::PlayHydraulics || w == When::PlayOnline ||
           w == When::AlwaysActive;
}

bool EffectiveAnalogMode() {
    return g_analog_stick;
}

bool BurnoutAutoHiddenLocked() {
    if (g_auto_gas) return true;
    const float speed_kmh = game::Telemetry().speed_kmh.load(std::memory_order_relaxed);
    if (speed_kmh >= kBurnoutHideSpeedKmh) g_burnout_fast_hidden = true;
    else if (speed_kmh < kBurnoutShowSpeedKmh) g_burnout_fast_hidden = false;
    return g_burnout_fast_hidden;
}

bool ButtonShown(size_t i) {
    const Button& b = kButtons[i];
    if (g_editing) {
        g_burnout_fast_hidden = false;
        if (b.when == When::AlwaysActive) return true;
        if (g_edit_menu_tab) {
            if (i == kIdxSteerStick) return g_analog_stick;
            if (i >= kIdxDpadUp && i <= kIdxDpadRight) return !g_analog_stick;
            return !IsGameplayButton(b.when);
        }
        if (b.when == When::PlaySteerBtn) return !g_analog_stick;
        if (b.when == When::PlayStick) return g_analog_stick;
        return IsGameplayButton(b.when);
    }
    if (g_layout[i].hidden) return false;

    const auto ctx = CurrentUiContext();
    if (ctx != game::UiContext::Gameplay) {
        g_burnout_fast_hidden = false;
    }
    if (ctx == game::UiContext::Loading || ctx == game::UiContext::FmvUnskippable ||
        ctx == game::UiContext::FmvSkippable) {
        return false;
    }
    // Exact NFSU2 hide-all mode: hide every touch button EXCEPT the top-right Settings button
    if (g_controls_hidden && i != kIdxEditBtn) {
        return false;
    }
    const bool analog = EffectiveAnalogMode();
    switch (b.when) {
        case When::AlwaysActive:
            return ctx == game::UiContext::Gameplay || ctx == game::UiContext::MainMenu ||
                   ctx == game::UiContext::Garage;
        case When::MainMenuOnly:
            return ctx == game::UiContext::MainMenu;
        case When::MenusAndGarage:
            if (i >= kIdxDpadUp && i <= kIdxDpadRight && analog) return false;
            return ctx == game::UiContext::MainMenu || ctx == game::UiContext::Garage;
        case When::SaveDelete:
            return ctx == game::UiContext::MainMenu &&
                   game::Telemetry().in_save_screen.load(std::memory_order_relaxed);
        case When::CityMap:
            return ctx == game::UiContext::MainMenu &&
                   game::Telemetry().in_city_map.load(std::memory_order_relaxed);
        case When::GarageColor:
            return ctx == game::UiContext::Garage &&
                   game::Telemetry().in_garage_custom_color.load(std::memory_order_relaxed);
        case When::Play:
            return ctx == game::UiContext::Gameplay;
        case When::PlayCar:
            return ctx == game::UiContext::Gameplay &&
                   (!game::Telemetry().is_bike.load(std::memory_order_relaxed) ||
                    !game::Opt().auto_weight_transfer);
        case When::PlaySteerBtn:
            return ctx == game::UiContext::Gameplay && !analog;
        case When::PlayStick:
            return (ctx == game::UiContext::Gameplay || IsMenuLike(ctx)) && analog;
        case When::PlayNos:
            return ctx == game::UiContext::Gameplay &&
                   (game::Telemetry().has_nos.load(std::memory_order_relaxed) ||
                    game::Telemetry().turbo_ready.load(std::memory_order_relaxed));
        case When::PlaySpecial:
            return ctx == game::UiContext::Gameplay &&
                   game::Telemetry().special_ready.load(std::memory_order_relaxed);
        case When::PlayHydraulics:
            return ctx == game::UiContext::Gameplay &&
                   game::Telemetry().has_hydraulics.load(std::memory_order_relaxed);
        case When::PlayOnline: {
            if (!game::Opt().online_mode || !online::IsConnected()) return false;
            if (ctx != game::UiContext::Gameplay) return false;
            const auto& tel = game::Telemetry();
            return !tel.in_city_map.load(std::memory_order_relaxed) &&
                   !tel.in_game_pause.load(std::memory_order_relaxed) &&
                   !tel.in_save_screen.load(std::memory_order_relaxed);
        }
    }
    return false;
}

void ButtonRect(size_t i, float& x0, float& y0, float& x1, float& y1) {
    const float w = Width();
    const float h = Height();
    const float cx = g_layout[i].x * w;
    const float cy = g_layout[i].y * h;
    const float half_h = g_layout[i].r * g_scale * h;
    const float half_w = half_h * kButtons[i].w_over_h;
    x0 = cx - half_w;
    y0 = cy - half_h;
    x1 = cx + half_w;
    y1 = cy + half_h;
}

struct AutoGasTarget {
    float gx0, gy0, gx1, gy1;
    float cx, cy, r;
};

AutoGasTarget ComputeAutoGasTarget() {
    AutoGasTarget t{};
    ButtonRect(kIdxGas, t.gx0, t.gy0, t.gx1, t.gy1);
    const float h = Height();
    const float s = UiScale(Width(), h);
    t.r = std::clamp(0.0525f * g_scale * h, 22.5f * s, 70.0f * s);
    t.cx = (t.gx0 + t.gx1) * 0.5f;
    const float min_cy = t.r + 8.0f * s;
    const float max_cy = std::max(min_cy, t.gy0 - t.r * 1.15f);
    t.cy = std::clamp(t.gy0 - g_auto_gas_dist * h, min_cy, max_cy);
    return t;
}

size_t HitButton(float x, float y) {
    // Exact NFSU2 RacingControlsView.hit() closest-center selection so adjacent buttons slide cleanly!
    size_t best = kButtonCount;
    float best_d2 = 1e30f;
    for (size_t i = 0; i < kButtonCount; i++) {
        if (!ButtonShown(i)) continue;
        float x0, y0, x1, y1;
        ButtonRect(i, x0, y0, x1, y1);
        const float cx = (x0 + x1) * 0.5f;
        const float cy = (y0 + y1) * 0.5f;
        const float bw = std::max(x1 - x0, 1.0f);
        const float bh = std::max(y1 - y0, 1.0f);
        const float dx = x - cx;
        const float dy = y - cy;
        float d2 = 0.0f;
        const bool rect_like = (i == kIdxGas || i == kIdxBrake || i == kIdxOk || i == kIdxBack ||
                                i == kIdxSteerLeft || i == kIdxSteerRight ||
                                i == kIdxDpadUp || i == kIdxDpadDown ||
                                i == kIdxDpadLeft || i == kIdxDpadRight);
        if (rect_like) {
            if (std::fabs(dx) > bw * 0.58f || std::fabs(dy) > bh * 0.58f) continue;
            const float nx = dx / bw;
            const float ny = dy / bh;
            d2 = nx * nx + ny * ny;
        } else {
            const float r = std::min(bw, bh) * 0.5f;
            const float limit = (i == kIdxSteerStick ? 1.25f : 1.15f) * r;
            if (dx * dx + dy * dy > limit * limit) continue;
            const float nx = dx / std::max(r, 1.0f);
            const float ny = dy / std::max(r, 1.0f);
            d2 = nx * nx + ny * ny;
        }
        if (d2 < best_d2) {
            best_d2 = d2;
            best = i;
        }
    }
    return best;
}

// ============================================================================
// Floating Draggable Layout Editor Card (Option A layout)
// (462x136dp card, 44x120dp bordered hamburger drag handle, Row 1 + Slider + Row 3 actions)
// ============================================================================
enum EditorBtn : int {
    kEdMinus = 0,
    kEdPlus,
    kEdSnap,
    kEdHide,
    kEdTab,
    kEdReset,
    kEdCancel,
    kEdSave,
    kEdCount,
};
constexpr float kMinRadius = 0.032f, kMaxRadius = 0.28f;
constexpr float kSizeStep = 1.1f;

bool Hideable(int i) { return i >= 0 && size_t(i) < kButtonCount && !kButtons[size_t(i)].keep; }

struct EditorCard {
    float s;
    float card[4];
    float grip[4];
    float btns[kEdCount][4];
    float opacity_bar[4];
    float slider_track[4];
};

void ClampEditorCard(float w, float h) {
    const float s = UiScale(w, h);
    const float w_dp = w / s;
    const float h_dp = h / s;
    const float min_cx = 237.0f / w_dp;
    const float max_cx = std::max(min_cx, (w_dp - 237.0f) / w_dp);
    const float min_top = 6.0f / h_dp;
    const float max_top = std::max(min_top, (h_dp - 142.0f) / h_dp);
    g_bar_cx = std::clamp(g_bar_cx, min_cx, max_cx);
    g_bar_top = std::clamp(g_bar_top, min_top, max_top);
}

EditorCard ComputeEditorCard() {
    const float w = Width(), h = Height();
    ClampEditorCard(w, h);
    const float s = UiScale(w, h);
    const float cx = (g_bar_cx * w) / s;
    const float ty = (g_bar_top * h) / s;

    EditorCard c{};
    c.s = s;
    auto set_dp = [s](float out[4], float x0, float y0, float x1, float y1) {
        out[0] = x0 * s;
        out[1] = y0 * s;
        out[2] = x1 * s;
        out[3] = y1 * s;
    };

    // Symmetric 462x136dp floating card with 44x120dp hamburger drag handle on the left
    set_dp(c.card,           cx - 231.0f, ty,         cx + 231.0f, ty + 136.0f);
    set_dp(c.grip,           cx - 223.0f, ty + 8.0f,  cx - 179.0f, ty + 128.0f);
    // Row 1 (height 38dp, 394dp span): - | + | SNAP ON/OFF | HIDE/SHOW | IN GAME / MENU
    set_dp(c.btns[kEdMinus], cx - 171.0f, ty + 8.0f,  cx - 135.0f, ty + 46.0f);
    set_dp(c.btns[kEdPlus],  cx - 129.0f, ty + 8.0f,  cx - 93.0f,  ty + 46.0f);
    set_dp(c.btns[kEdSnap],  cx - 87.0f,  ty + 8.0f,  cx + 5.0f,   ty + 46.0f);
    set_dp(c.btns[kEdHide],  cx + 11.0f,  ty + 8.0f,  cx + 121.0f, ty + 46.0f);
    set_dp(c.btns[kEdTab],   cx + 127.0f, ty + 8.0f,  cx + 223.0f, ty + 46.0f);
    // Row 2 (height 36dp): NFSU2-style interactive Opacity Slider (10% - 100%)
    set_dp(c.opacity_bar,    cx - 171.0f, ty + 50.0f, cx + 223.0f, ty + 86.0f);
    set_dp(c.slider_track,   cx - 84.0f,  ty + 65.0f, cx + 164.0f, ty + 71.0f);
    // Row 3 (height 38dp, 394dp span): RESET | CANCEL | SAVE
    set_dp(c.btns[kEdReset],  cx - 171.0f, ty + 90.0f, cx - 45.0f,  ty + 128.0f);
    set_dp(c.btns[kEdCancel], cx - 37.0f,  ty + 90.0f, cx + 89.0f,  ty + 128.0f);
    set_dp(c.btns[kEdSave],   cx + 97.0f,  ty + 90.0f, cx + 223.0f, ty + 128.0f);

    return c;
}

void UpdateOpacityFromSliderLocked(float x, const EditorCard& c) {
    const float span = std::max(c.slider_track[2] - c.slider_track[0], 1.0f);
    const float t = std::clamp((x - c.slider_track[0]) / span, 0.0f, 1.0f);
    const int pct = std::clamp(int(std::lround(10.0f + t * 90.0f)), 10, 100);
    g_opacity = float(pct) / 100.0f;
}

void OpenEditor() {
    g_before = g_layout;
    g_before_opacity = g_opacity;
    g_before_auto_gas_dist = g_auto_gas_dist;
    ClearAutoGasLocked();
    g_auto_gas_editing_drag = false;
    g_selected = -1;
    g_edit_moved = false;
    g_edit_menu_tab = IsMenuLike(CurrentUiContext());
    g_bar_cx = 0.50f;
    g_bar_top = (16.0f * UiScale(Width(), Height())) / Height();
    g_bar_dragging = false;
    g_opacity_dragging = false;
    g_editing = true;
}

void CloseEditor(bool keep) {
    if (keep) {
        SaveLayout();
    } else {
        g_layout = g_before;
        g_opacity = g_before_opacity;
        g_auto_gas_dist = g_before_auto_gas_dist;
    }
    g_selected = -1;
    g_edit_moved = false;
    g_bar_dragging = false;
    g_opacity_dragging = false;
    g_auto_gas_editing_drag = false;
    g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
    g_editing = false;
}

void Resize(size_t i, float r) {
    const float clamped = std::clamp(r, kMinRadius, kMaxRadius);
    g_layout[i].r = clamped;
    // Symmetry pair sizing when SNAP is active: keep Steer L/R and D-Pad tiles uniform
    if (g_snap_grid) {
        if (i == kIdxSteerLeft || i == kIdxSteerRight) {
            g_layout[kIdxSteerLeft].r = clamped;
            g_layout[kIdxSteerRight].r = clamped;
        } else if (i == kIdxDpadUp || i == kIdxDpadDown || i == kIdxDpadLeft || i == kIdxDpadRight) {
            g_layout[kIdxDpadUp].r = clamped;
            g_layout[kIdxDpadDown].r = clamped;
            g_layout[kIdxDpadLeft].r = clamped;
            g_layout[kIdxDpadRight].r = clamped;
        } else if (i == kIdxCityLeft || i == kIdxCityRight) {
            g_layout[kIdxCityLeft].r = clamped;
            g_layout[kIdxCityRight].r = clamped;
        } else if (i == kIdxBrightMinus || i == kIdxBrightPlus) {
            g_layout[kIdxBrightMinus].r = clamped;
            g_layout[kIdxBrightPlus].r = clamped;
        }
    }
}

constexpr uint64_t kStepMs = 110, kRepeatAfterMs = 420, kRepeatMs = 160;
bool DpadStep(uint64_t held) {
    if (held < kStepMs) return true;
    return held >= kRepeatAfterMs && (held - kRepeatAfterMs) % kRepeatMs < kStepMs / 2;
}
bool IsMenuDpad(size_t i) {
    return (kButtons[i].when == When::MainMenuOnly || kButtons[i].when == When::MenusAndGarage) &&
           kButtons[i].press >= kBit && kButtons[i].press < kBit + 4;
}

void Recount() {
    std::fill(std::begin(g_pressed), std::end(g_pressed), false);
    const uint64_t now = NowMs();
    for (const Finger& f : g_fingers) {
        if (f.role == Role::Button && f.button < kButtonCount) {
            g_pressed[f.button] = !IsMenuDpad(f.button) || DpadStep(now - f.down_ms);
        }
    }
}

void EditDown(Finger& f, float x, float y) {
    const EditorCard c = ComputeEditorCard();
    auto in_rect = [x, y](const float r[4]) { return x >= r[0] && x <= r[2] && y >= r[1] && y <= r[3]; };

    // Inside floating NFSU2 editor card?
    if (in_rect(c.card)) {
        // Left grip handle -> drag toolbar card immediately
        if (in_rect(c.grip)) {
            f.role = Role::ToolbarDrag;
            f.x0 = x - g_bar_cx * Width();
            f.y0 = y - g_bar_top * Height();
            g_bar_dragging = true;
            return;
        }
        // Row 3: Interactive Opacity Slider (10% - 100%)
        if (in_rect(c.opacity_bar)) {
            f.role = Role::OpacitySlider;
            g_opacity_dragging = true;
            g_edit_moved = true;
            UpdateOpacityFromSliderLocked(x, c);
            return;
        }
        // Check action buttons inside card (exact NFSU2 RacingControlsView layout)
        for (int i = 0; i < kEdCount; ++i) {
            if (!in_rect(c.btns[i])) continue;
            switch (i) {
                case kEdReset:
                    g_layout = ComputeDefaultLayout(Width(), Height());
                    g_opacity = kDefaultOpacity;
                    g_auto_gas_dist = kDefaultAutoGasDist;
                    g_selected = -1;
                    g_edit_moved = true;
                    g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
                    return;
                case kEdMinus:
                    if (g_selected >= 0 && size_t(g_selected) < kButtonCount) {
                        Resize(size_t(g_selected), g_layout[size_t(g_selected)].r / kSizeStep);
                        g_edit_moved = true;
                    }
                    return;
                case kEdPlus:
                    if (g_selected >= 0 && size_t(g_selected) < kButtonCount) {
                        Resize(size_t(g_selected), g_layout[size_t(g_selected)].r * kSizeStep);
                        g_edit_moved = true;
                    }
                    return;
                case kEdCancel:
                    CloseEditor(false);
                    return;
                case kEdSave:
                    CloseEditor(true);
                    return;
                case kEdTab:
                    g_edit_menu_tab = !g_edit_menu_tab;
                    g_selected = -1;
                    g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
                    return;
                case kEdSnap:
                    g_snap_grid = !g_snap_grid;
                    g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
                    return;
                case kEdHide:
                    if (Hideable(g_selected)) {
                        g_layout[size_t(g_selected)].hidden ^= true;
                        g_edit_moved = true;
                    } else {
                        // Exact NFSU2 HIDE BUTTON / SHOW BUTTON toggle when no hideable control is selected
                        g_controls_hidden = !g_controls_hidden;
                        CloseEditor(true);
                    }
                    return;
                default:
                    return;
            }
        }
        // Touched card background outside buttons -> drag toolbar card anywhere on screen!
        f.role = Role::ToolbarDrag;
        f.x0 = x - g_bar_cx * Width();
        f.y0 = y - g_bar_top * Height();
        g_bar_dragging = true;
        return;
    }

    for (const Finger& d : g_fingers) {
        if (d.role != Role::Drag) continue;
        f.role = Role::Pinch;
        f.button = d.button;
        f.x0 = std::max(std::hypot(x - d.x, y - d.y), 1.0f);
        f.y0 = g_layout[d.button].r;
        g_edit_moved = true;
        return;
    }
    if (!g_edit_menu_tab && g_selected == int(kIdxGas) && !g_layout[kIdxGas].hidden) {
        const AutoGasTarget ag = ComputeAutoGasTarget();
        const float dx = x - ag.cx;
        const float dy = y - ag.cy;
        const float hit_r = ag.r * 1.45f;
        if (dx * dx + dy * dy <= hit_r * hit_r) {
            f.role = Role::AutoGasRange;
            f.button = kIdxGas;
            f.y0 = y - ag.cy;
            g_auto_gas_editing_drag = true;
            g_edit_moved = true;
            return;
        }
    }
    size_t b = HitButton(x, y);
    // Exact NFSU2 behavior: tapping the top-right Settings button again closes editor if nothing was moved
    if (!g_edit_moved && b == kIdxEditBtn) {
        CloseEditor(false);
        return;
    }
    if (b >= kButtonCount) {
        g_selected = -1;
        return;
    }
    g_selected = int(b);
    f.role = Role::Drag;
    f.button = b;
    f.x0 = x - g_layout[b].x * Width();
    f.y0 = y - g_layout[b].y * Height();
}

void UpdateAnalogStickLocked(float x, float y) {
    float x0, y0, x1, y1;
    ButtonRect(kIdxSteerStick, x0, y0, x1, y1);
    const float cx = (x0 + x1) * 0.5f;
    const float cy = (y0 + y1) * 0.5f;
    const float radius = std::max((y1 - y0) * 0.5f, 1.0f);
    float dx = (x - cx) / radius;
    float dy = (y - cy) / radius;
    const float mag = std::hypot(dx, dy);
    if (mag > 1.0f) {
        dx /= mag;
        dy /= mag;
    }
    auto shape_axis = [](float v) -> float {
        constexpr float kDeadzone = 0.02f;
        const float av = std::fabs(v);
        if (av <= kDeadzone) return 0.0f;
        const float norm = std::clamp((av - kDeadzone) / (1.0f - kDeadzone), 0.0f, 1.0f);
        // High-sensitivity mobile response: fast initial bite, reaches full steering lock around ~64% travel
        const float boosted = std::clamp(norm * 1.55f, 0.0f, 1.0f);
        const float curved = std::pow(boosted, 0.78f);
        return std::copysign(std::clamp(curved, 0.0f, 1.0f), v);
    };
    g_stick_raw_x = dx;
    g_stick_raw_y = dy;
    g_stick_x = shape_axis(dx);
    g_stick_y = shape_axis(dy);
}

bool IsNoSlideButton(size_t b) {
    return b == kIdxPause || b == kIdxMap || b == kIdxModeSwap || b == kIdxEditBtn ||
           b == kIdxQuickChat || b == kIdxDeleteSave || b == kIdxCityLeft || b == kIdxCityRight;
}

bool TryPromoteLoadingFingerLocked(Finger& f, uint64_t now) {
    if (f.role != Role::None || !f.started_loading || g_editing || g_controls_hidden ||
        CurrentUiContext() != game::UiContext::Gameplay) {
        return false;
    }
    const size_t hit = HitButton(f.x, f.y);
    if (hit >= kButtonCount || IsNoSlideButton(hit)) {
        return false;
    }
    f.started_loading = false;
    if (hit == kIdxSteerStick && EffectiveAnalogMode()) {
        f.role = Role::AnalogStick;
        f.button = kIdxSteerStick;
    } else {
        f.role = Role::Button;
        f.button = hit;
        f.from_gas = (hit == kIdxGas);
        f.down_ms = now;
    }
    return true;
}

// ============================================================================
// Online Quick Chat 8-Preset Picker (anchored to kIdxQuickChat touchscreen button;
// chat message text feed itself renders natively inside MC3's HUD via sub_000EAE40)
// ============================================================================
bool g_quick_chat_open = false;

bool QuickChatUiEligible(game::UiContext ctx) {
    if (!game::Opt().online_mode || !online::IsConnected()) return false;
    if (ctx != game::UiContext::Gameplay) return false;
    const auto& tel = game::Telemetry();
    if (tel.in_city_map.load(std::memory_order_relaxed) ||
        tel.in_game_pause.load(std::memory_order_relaxed) ||
        tel.in_save_screen.load(std::memory_order_relaxed)) {
        return false;
    }
    return true;
}

void QuickChatItemRect(float w, float h, size_t idx, float& x0, float& y0, float& x1, float& y1) {
    const float s = UiScale(w, h);
    float bx0 = 0.0f, by0 = 0.0f, bx1 = 0.0f, by1 = 0.0f;
    ButtonRect(kIdxQuickChat, bx0, by0, bx1, by1);
    const float cell_w = 148.0f * s;
    const float cell_h = 28.0f * s;
    const float gap = 5.0f * s;
    const float grid_w = cell_w * 2.0f + gap;
    const float grid_h = cell_h * 4.0f + gap * 3.0f;

    float origin_x = bx0;
    if (origin_x + grid_w > w - 12.0f * s) {
        origin_x = std::max(12.0f * s, bx1 - grid_w);
    }
    float origin_y = by1 + 8.0f * s;
    if (origin_y + grid_h > h - 12.0f * s) {
        origin_y = std::max(12.0f * s, by0 - grid_h - 8.0f * s);
    }

    const size_t col = idx % 2u;
    const size_t row = idx / 2u;
    x0 = origin_x + float(col) * (cell_w + gap);
    y0 = origin_y + float(row) * (cell_h + gap);
    x1 = x0 + cell_w;
    y1 = y0 + cell_h;
}

// Handle tap on Quick Chat preset item when picker is open. Returns true if consumed.
bool HandleQuickChatTapLocked(float x, float y, game::UiContext ctx, int& out_send_preset) {
    out_send_preset = -1;
    if (!QuickChatUiEligible(ctx) || g_controls_hidden) {
        g_quick_chat_open = false;
        return false;
    }
    if (!g_quick_chat_open) return false;
    const float w = Width();
    const float h = Height();
    const int count = online::QuickChatPresetCount();
    for (int i = 0; i < count; ++i) {
        float ix0, iy0, ix1, iy1;
        QuickChatItemRect(w, h, static_cast<size_t>(i), ix0, iy0, ix1, iy1);
        if (x >= ix0 && x <= ix1 && y >= iy0 && y <= iy1) {
            out_send_preset = i;
            g_quick_chat_open = false;
            return true;
        }
    }
    return false;
}

void FingerDown(SDL_FingerID id, float x, float y) {
    const uint64_t now = NowMs();
    StartFadeLocked(1.0f, now);  // Smooth 200ms fade-in whenever screen is touched!

    Finger f;
    f.id = id;
    f.x0 = f.x = f.last_x = x;
    f.y0 = f.y = f.last_y = y;
    f.down_ms = f.last_move_ms = now;
    if (g_advanced_open.load(std::memory_order_relaxed)) {
        const AdvLayout L = ComputeAdvancedLayout(Width(), Height());
        g_adv_pressed = HitAdvancedTarget(L, x, y);
        if (g_adv_pressed >= 0 && g_adv_pressed < 6) g_adv_focus = g_adv_pressed;
        g_fingers.push_back(f);
        return;
    }
    if (g_editing) {
        EditDown(f, x, y);
        g_fingers.push_back(f);
        return;
    }
    input::g_touch = true;

    const auto ctx = CurrentUiContext();
    if (ctx == game::UiContext::FmvSkippable) {
        // Touch & hold ANYWHERE on screen to animate start.svg circular ring and skip FMV!
        f.role = Role::FmvHold;
        g_fmv_skip_fired = false;
        g_fingers.push_back(f);
        return;
    }
    if (ctx == game::UiContext::FmvUnskippable || ctx == game::UiContext::Loading) {
        f.started_loading = (ctx == game::UiContext::Loading);
        g_fingers.push_back(f);
        return;
    }

    // Server Status screen: tapping the center billboard window copies the player's User ID.
    if (online::IsServerStatusScreenOpen() && Width() > 0.0f && Height() > 0.0f) {
        const float nx = x / Width();
        const float ny = y / Height();
        if (nx >= 0.28f && nx <= 0.72f && ny >= 0.12f && ny <= 0.90f) {
            online::CopyLocalUserIdToClipboard();
            f.role = Role::None;
            g_fingers.push_back(f);
            return;
        }
    }

    // Native Verify Files screen: tapping the center window re-runs verification when idle/complete/failed.
    if (host::IsVerifyScreenOpen() && Width() > 0.0f && Height() > 0.0f) {
        const float nx = x / Width();
        const float ny = y / Height();
        if (nx >= 0.28f && nx <= 0.72f && ny >= 0.12f && ny <= 0.90f) {
            const host::VerifyStatusSnapshot vst = host::GetVerifyStatus();
            if (vst.state == 0 || vst.state == 4 || vst.state == 5) {
                host::StartVerifyFiles();
            }
            f.role = Role::None;
            g_fingers.push_back(f);
            return;
        }
    }

    // Online Quick Chat button & preset picker tap handling (consumes tap cleanly before driving controls)
    {
        int send_preset = -1;
        if (HandleQuickChatTapLocked(x, y, ctx, send_preset)) {
            if (send_preset >= 0) {
                online::SendQuickChat(send_preset);
            }
            f.role = Role::None;
            g_fingers.push_back(f);
            return;
        }
    }

    // Interactive first-time spotlight hints: tapping the glowing target button immediately triggers it,
    // marks the hint completed, and smoothly restores full brightness (and 100% speed for slow-mo hints).
    if (g_tut_active != TutKind::None && ctx == game::UiContext::Gameplay) {
        const size_t target_idx = TutTargetIdx(g_tut_active);
        const uint32_t bit = TutBitOf(g_tut_active);
        if (target_idx < kButtonCount) {
            float tx0, ty0, tx1, ty1;
            ButtonRect(target_idx, tx0, ty0, tx1, ty1);
            const float tcx = (tx0 + tx1) * 0.5f;
            const float tcy = (ty0 + ty1) * 0.5f;
            const float trad = std::max(tx1 - tx0, ty1 - ty0) * 0.5f * 1.45f;
            const float d2 = (x - tcx) * (x - tcx) + (y - tcy) * (y - tcy);
            if (d2 <= trad * trad) {
                game::Opt().tutorial_seen |= bit;
                g_tut_save_pending.store(true, std::memory_order_relaxed);
                if (TutUsesSlowMo(g_tut_active)) {
                    g_tut_fire_kind = g_tut_active;
                    g_tut_fire_pulse_until = now + 180u;
                }
                g_tut_active = TutKind::None;
                g_tut_cooldown_until = now + 2000u;
                f.role = Role::Button;
                f.button = target_idx;
                f.from_gas = (target_idx == kIdxGas);
                g_fingers.push_back(f);
                Recount();
                LOGI("[OK] touch: first-time spotlight hint (bit 0x%X) tapped", bit);
                return;
            }
        }
        // Only slow-mo spotlights lock out stray taps (with 8s auto-dismiss safety); Launch stays non-blocking.
        if (TutUsesSlowMo(g_tut_active)) {
            if (g_tut_started_ms != 0 && now > g_tut_started_ms + 8000u) {
                game::Opt().tutorial_seen |= bit;
                g_tut_save_pending.store(true, std::memory_order_relaxed);
                g_tut_active = TutKind::None;
                g_tut_cooldown_until = now + 2000u;
            }
            g_fingers.push_back(f);
            return;
        }
    }

    if (ctx == game::UiContext::Gameplay && g_auto_gas && ButtonShown(kIdxGas)) {
        const AutoGasTarget ag = ComputeAutoGasTarget();
        const float dx = x - ag.cx;
        const float dy = y - ag.cy;
        const float hit_r = ag.r * 1.45f;
        if (dx * dx + dy * dy <= hit_r * hit_r) {
            ClearAutoGasLocked();
            f.role = Role::None;
            g_fingers.push_back(f);
            Recount();
            return;
        }
    }

    const size_t b = HitButton(x, y);
    if (b == kIdxSteerStick && EffectiveAnalogMode() &&
        (ctx == game::UiContext::Gameplay || IsMenuLike(ctx))) {
        f.role = Role::AnalogStick;
        f.button = kIdxSteerStick;
        UpdateAnalogStickLocked(x, y);
    } else if (b < kButtonCount) {
        if (ctx == game::UiContext::Gameplay && b == kIdxGas && g_auto_gas) {
            ClearAutoGasLocked();  // Press Gas again to cancel Auto-Gas
        }
        f.role = Role::Button;
        f.button = b;
        f.from_gas = (b == kIdxGas);
        if (IsMenuDpad(b)) {
            const int bit = kButtons[b].press - kBit;
            if (bit >= 0 && bit < 4) {
                g_pulse_until[bit] = std::max(g_pulse_until[bit], now + 45u);
            }
        }
        if ((b == kIdxCityLeft || b == kIdxCityRight) && !(game::Opt().tutorial_seen & kTutBitCityMap)) {
            game::Opt().tutorial_seen |= kTutBitCityMap;
            g_tut_save_pending.store(true, std::memory_order_relaxed);
        }
    } else {
        const float w = Width();
        const float h = Height();
        if (IsOrbitContext(ctx)) {
            if (ctx == game::UiContext::Garage && !(game::Opt().tutorial_seen & kTutBitGarage)) {
                game::Opt().tutorial_seen |= kTutBitGarage;
                g_tut_save_pending.store(true, std::memory_order_relaxed);
            }
            // Native 1:1 direct-touch Garage/Pause camera rotation (or 2-finger pinch-to-zoom!)
            const Finger* existing_orbit = nullptr;
            for (const Finger& o : g_fingers) {
                if (o.role == Role::GarageOrbit || o.role == Role::GaragePinch) {
                    existing_orbit = &o;
                    break;
                }
            }
            if (existing_orbit != nullptr) {
                f.role = Role::GaragePinch;
                g_garage_pinch_dist = std::max(std::hypot(x - existing_orbit->x, y - existing_orbit->y), 1.0f);
                g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
                game::SetGarageTouchActive(true);
            } else {
                f.role = Role::GarageOrbit;
                g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
                g_orbit_last_ms = now;
                game::SetGarageTouchActive(true);
            }
        } else if (ctx == game::UiContext::Gameplay &&
                   x >= w * 0.30f && x <= w * 0.70f && y >= h * 0.80f) {
            f.role = Role::RadioSwipe;
        } else {
            // NFSU2-style free slide-across: start on open screen and drag into any button without lifting!
            f.role = Role::Button;
            f.button = kButtonCount;
        }
    }
    g_fingers.push_back(f);
    Recount();
}

void FingerMove(SDL_FingerID id, float x, float y) {
    const float w = Width();
    const float h = Height();
    const uint64_t now = NowMs();

    if (g_advanced_open.load(std::memory_order_relaxed)) {
        for (Finger& f : g_fingers) {
            if (f.id == id) {
                f.x = x;
                f.y = y;
            }
        }
        return;
    }

    for (Finger& f : g_fingers) {
        if (f.id != id) continue;
        f.x = x;
        f.y = y;
        if (TryPromoteLoadingFingerLocked(f, now) && f.role == Role::AnalogStick) {
            UpdateAnalogStickLocked(x, y);
            continue;
        }
        if (f.role == Role::ToolbarDrag) {
            g_bar_cx = (x - f.x0) / w;
            g_bar_top = (y - f.y0) / h;
            ClampEditorCard(w, h);
            continue;
        }
        if (f.role == Role::OpacitySlider) {
            const EditorCard c = ComputeEditorCard();
            UpdateOpacityFromSliderLocked(x, c);
            continue;
        }
        if (f.role == Role::AutoGasRange) {
            float gx0, gy0, gx1, gy1;
            ButtonRect(kIdxGas, gx0, gy0, gx1, gy1);
            const float new_cy = y - f.y0;
            g_auto_gas_dist = std::clamp((gy0 - new_cy) / std::max(h, 1.0f), kMinAutoGasDist, kMaxAutoGasDist);
            g_edit_moved = true;
            continue;
        }
        if (f.role == Role::Drag) {
            Place& p = g_layout[f.button];
            float nx = std::clamp((x - f.x0) / w, 0.02f, 0.98f);
            float ny = std::clamp((y - f.y0) / h, 0.04f, 0.96f);
            if (!g_edit_moved && (std::fabs(nx - p.x) > 0.004f || std::fabs(ny - p.y) > 0.004f)) {
                g_edit_moved = true;
            }
            g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
            if (g_snap_grid) {
                bool snapped_x = false, snapped_y = false;
                // 1. Magnetic center-screen alignment
                if (std::fabs(nx - 0.50f) < 0.012f) { nx = 0.50f; g_guide_x = 0.50f; snapped_x = true; }
                if (std::fabs(ny - 0.50f) < 0.014f) { ny = 0.50f; g_guide_y = 0.50f; snapped_y = true; }
                // 2. Magnetic partner & horizontal mirror symmetry alignment with other visible buttons
                float best_dx = 0.012f, best_dy = 0.014f, best_mx = 0.012f;
                for (size_t j = 0; j < kButtonCount; ++j) {
                    if (j == f.button || !ButtonShown(j)) continue;
                    const Place& o = g_layout[j];
                    if (!snapped_y) {
                        const float dy = std::fabs(ny - o.y);
                        if (dy < best_dy) {
                            best_dy = dy;
                            ny = o.y;
                            g_guide_y = o.y;
                        }
                    }
                    if (!snapped_x) {
                        const float dx = std::fabs(nx - o.x);
                        if (dx < best_dx) {
                            best_dx = dx;
                            nx = o.x;
                            g_guide_x = o.x;
                            g_guide_mirror_x = -1.0f;
                        }
                        const float mx = 1.0f - o.x;
                        const float dmx = std::fabs(nx - mx);
                        if (dmx < best_mx && dmx < best_dx) {
                            best_mx = dmx;
                            nx = mx;
                            g_guide_x = mx;
                            g_guide_mirror_x = o.x;
                        }
                    }
                }
                // 3. Soft 2.5% grid snap on free axes
                if (g_guide_x < 0.0f) nx = std::clamp(std::round(nx / 0.025f) * 0.025f, 0.02f, 0.98f);
                if (g_guide_y < 0.0f) ny = std::clamp(std::round(ny / 0.025f) * 0.025f, 0.04f, 0.96f);
            }
            p.x = nx;
            p.y = ny;
        }
        if (f.role == Role::Drag || f.role == Role::Pinch) {
            for (const Finger& o : g_fingers) {
                const Finger& pinch = f.role == Role::Pinch ? f : o;
                const Finger& drag = f.role == Role::Pinch ? o : f;
                if (&o == &f || pinch.role != Role::Pinch || drag.role != Role::Drag || pinch.button != drag.button) continue;
                Resize(f.button, pinch.y0 * std::hypot(pinch.x - drag.x, pinch.y - drag.y) / pinch.x0);
            }
        }
        if (f.role == Role::AnalogStick) {
            UpdateAnalogStickLocked(x, y);
            continue;
        }
        if (f.role == Role::Button) {
            // Exact NFSU2 non-sliding header buttons (Mode Swap, Layout Settings, Pause, Map, Quick Chat)
            if (f.button < kButtonCount &&
                (f.button == kIdxModeSwap || f.button == kIdxEditBtn || f.button == kIdxMap || f.button == kIdxQuickChat)) {
                continue;
            }
            // Skip redundant 24-button HitButton() scans on sub-pixel touch jitter (240Hz digitizer noise)
            const float jdx = x - f.last_x;
            const float jdy = y - f.last_y;
            if (jdx * jdx + jdy * jdy < 4.0f) {
                continue;
            }
            f.last_x = x;
            f.last_y = y;

            if (!f.from_gas && f.button == kIdxGas) {
                f.from_gas = true;
            }
            if (f.from_gas && !g_editing && CurrentUiContext() == game::UiContext::Gameplay && ButtonShown(kIdxGas)) {
                const AutoGasTarget ag = ComputeAutoGasTarget();
                const float margin_x = std::max(ag.r * 2.4f, (ag.gx1 - ag.gx0) * 0.65f);
                const bool in_corridor = (x >= ag.gx0 - margin_x) && (x <= ag.gx1 + margin_x);
                const bool above_gas = in_corridor && (y < ag.gy0 + (ag.gy1 - ag.gy0) * 0.20f);
                if (above_gas) {
                    f.button = kIdxGas;
                    f.gas_drag_up = true;
                    const bool armed = (y <= ag.cy + ag.r * 1.35f);
                    if (armed && !f.gas_armed) {
                        f.gas_arm_ms = now;
                    } else if (!armed) {
                        f.gas_arm_ms = 0;
                    }
                    f.gas_armed = armed;
                    if (armed && game::Telemetry().race_countdown.load(std::memory_order_relaxed)) {
                        g_auto_gas = true;  // Immediate lock during Auto Burnout countdown
                    }
                    continue;
                }
                f.gas_drag_up = false;
                f.gas_armed = false;
                f.gas_arm_ms = 0;
            }
            // NFSU2-style free slide-across touching: glide seamlessly into or between any buttons!
            const size_t hit = HitButton(x, y);
            if (hit < kButtonCount && IsNoSlideButton(hit) && f.button != hit) {
                // Guard: never accidentally slide-trigger Pause, Mode Swap, or Layout Settings
                f.button = kButtonCount;
            } else if (hit == kIdxSteerStick) {
                const bool stick_busy = std::any_of(g_fingers.begin(), g_fingers.end(),
                    [&](const Finger& o) { return &o != &f && o.role == Role::AnalogStick; });
                if (!stick_busy && f.button == kButtonCount) {
                    f.role = Role::AnalogStick;
                    f.button = kIdxSteerStick;
                    UpdateAnalogStickLocked(x, y);
                }
            } else if (hit != f.button) {
                const bool keep_from_gas = f.from_gas && hit == kButtonCount &&
                                         ButtonShown(kIdxGas);
                f.button = hit;
                f.from_gas = (hit == kIdxGas) || keep_from_gas;
                f.down_ms = now;
            }
        }
        if (f.role == Role::RadioSwipe && !f.swipe_fired) {
            const size_t hit = HitButton(x, y);
            if (hit < kButtonCount && !IsNoSlideButton(hit) && hit != kIdxSteerStick) {
                // Finger glided into a driving button before triggering swipe -> seamlessly engage it!
                f.role = Role::Button;
                f.button = hit;
                f.from_gas = (hit == kIdxGas);
                f.down_ms = now;
                continue;
            }
            const float dx = x - f.x0;
            const float dy = y - f.y0;
            if (std::fabs(dx) >= w * 0.06f && std::fabs(dx) > std::fabs(dy) * 1.25f) {
                f.swipe_fired = true;
                if (dx > 0.0f) {
                    g_pulse_until[3] = now + kPulseMs;
                    g_radio_toast_dir = 1;
                } else {
                    g_pulse_until[2] = now + kPulseMs;
                    g_radio_toast_dir = -1;
                }
                g_radio_toast_until = now + kToastMs;
            }
        }
        if (f.role == Role::GarageOrbit || f.role == Role::GaragePinch) {
            const Finger* pinch_other = nullptr;
            for (const Finger& o : g_fingers) {
                if (&o != &f && (o.role == Role::GarageOrbit || o.role == Role::GaragePinch)) {
                    pinch_other = &o;
                    break;
                }
            }
            if (pinch_other != nullptr) {
                // 2-finger pinch-to-zoom directly drives MC3D's garage FOV/zoom
                const float dist = std::max(std::hypot(f.x - pinch_other->x, f.y - pinch_other->y), 1.0f);
                if (g_garage_pinch_dist > 1.0f) {
                    const float norm_delta = (dist - g_garage_pinch_dist) / std::max(std::min(w, h), 1.0f);
                    game::AddGarageTouchOrbit(0.0f, 0.0f, norm_delta * 42.0f);
                }
                g_garage_pinch_dist = dist;
                f.last_x = x;
                f.last_y = y;
                f.last_move_ms = now;
            } else if (f.role == Role::GarageOrbit) {
                // 1-finger 1:1 native touch car rotation directly into MC3D's polar camera angles!
                const float dx = x - f.last_x;
                const float dy = y - f.last_y;
                const float dt_sec = std::clamp(float(now > f.last_move_ms ? (now - f.last_move_ms) : 8u) * 0.001f, 0.004f, 0.08f);
                f.last_x = x;
                f.last_y = y;
                f.last_move_ms = now;

                const float dyaw = -(dx / std::max(w, 1.0f)) * 4.4f;
                const float dpitch = (dy / std::max(h, 1.0f)) * 2.0f;
                if (std::fabs(dyaw) > 1e-5f || std::fabs(dpitch) > 1e-5f) {
                    game::AddGarageTouchOrbit(dyaw, dpitch, 0.0f);
                    // Smoothly track release fling velocity (rad/s) for natural mobile coasting
                    const float inst_vy = std::clamp(dyaw / dt_sec, -10.0f, 10.0f);
                    const float inst_vp = std::clamp(dpitch / dt_sec, -5.0f, 5.0f);
                    g_orbit_vel_yaw = g_orbit_vel_yaw * 0.45f + inst_vy * 0.55f;
                    g_orbit_vel_pitch = g_orbit_vel_pitch * 0.45f + inst_vp * 0.55f;
                    g_orbit_last_ms = now;
                }
            }
        }
    }
    Recount();
}

void FingerUp(SDL_FingerID id) {
    if (g_advanced_open.load(std::memory_order_relaxed)) {
        int released_target = -1;
        for (const Finger& f : g_fingers) {
            if (f.id == id) {
                const AdvLayout L = ComputeAdvancedLayout(Width(), Height());
                const int up_hit = HitAdvancedTarget(L, f.x, f.y);
                if (up_hit == g_adv_pressed && up_hit >= 0) {
                    released_target = up_hit;
                }
            }
        }
        g_adv_pressed = -1;
        std::erase_if(g_fingers, [id](const Finger& f) { return f.id == id; });
        if (released_target >= 0) {
            const vkdrv::DriverRuntimeStatus st = vkdrv::GetStatus();
            g_adv_deferred_action = ResolveAdvancedButtonAction(released_target, st);
        }
        return;
    }
    bool open_editor = false;
    bool toggle_mode = false;
    bool toggle_quick_chat = false;
    const uint64_t now = NowMs();
    const auto ctx = CurrentUiContext();
    for (const Finger& f : g_fingers) {
        if (f.id != id || g_editing) continue;
        if (f.role == Role::Button) {
            if (ctx == game::UiContext::Gameplay && f.from_gas && f.gas_armed) {
                g_auto_gas = true;
            }
            if (HitButton(f.x, f.y) == f.button) {
                if (f.button == kIdxModeSwap) toggle_mode = true;
                else if (f.button == kIdxEditBtn) open_editor = true;
                else if (f.button == kIdxQuickChat) toggle_quick_chat = true;
            }
        }
        // If finger paused still for > 90ms before lifting, stop momentum cleanly (no unwanted drift)
        if (f.role == Role::GarageOrbit && now > f.last_move_ms + 90u) {
            g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
        }
    }

    std::erase_if(g_fingers, [id](const Finger& f) { return f.id == id; });
    if (std::none_of(g_fingers.begin(), g_fingers.end(),
                     [](const Finger& f) { return f.role == Role::AutoGasRange; })) {
        g_auto_gas_editing_drag = false;
    }
    if (std::none_of(g_fingers.begin(), g_fingers.end(),
                     [](const Finger& f) { return f.role == Role::Drag; })) {
        g_guide_x = g_guide_y = g_guide_mirror_x = -1.0f;
    }
    if (std::none_of(g_fingers.begin(), g_fingers.end(),
                     [](const Finger& f) { return f.role == Role::ToolbarDrag; })) {
        g_bar_dragging = false;
    }
    if (std::none_of(g_fingers.begin(), g_fingers.end(),
                     [](const Finger& f) { return f.role == Role::OpacitySlider; })) {
        g_opacity_dragging = false;
    }
    if (std::none_of(g_fingers.begin(), g_fingers.end(),
                     [](const Finger& f) { return f.role == Role::AnalogStick; })) {
        g_stick_raw_x = g_stick_raw_y = g_stick_x = g_stick_y = 0.0f;
    }
    int orbit_count = 0;
    Finger* lone_orbit = nullptr;
    for (Finger& rem : g_fingers) {
        if (rem.role == Role::GarageOrbit || rem.role == Role::GaragePinch) {
            ++orbit_count;
            lone_orbit = &rem;
        }
    }
    if (orbit_count < 2) {
        g_garage_pinch_dist = 0.0f;
    }
    if (orbit_count == 1 && lone_orbit != nullptr && lone_orbit->role == Role::GaragePinch) {
        // Promote remaining pinch finger cleanly to 1-finger orbit without any jump
        lone_orbit->role = Role::GarageOrbit;
        lone_orbit->last_x = lone_orbit->x;
        lone_orbit->last_y = lone_orbit->y;
        lone_orbit->last_move_ms = now;
        g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
    }
    if (orbit_count == 0) {
        game::SetGarageTouchActive(false);
        g_orbit_last_ms = now;
    }

    if (open_editor) {
        g_fingers.clear();
        g_stick_raw_x = g_stick_raw_y = g_stick_x = g_stick_y = 0.0f;
        g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
        g_garage_pinch_dist = 0.0f;
        game::ClearGarageTouchOrbit();
        Recount();
        OpenEditor();
        return;
    }
    if (toggle_quick_chat) {
        g_quick_chat_open = QuickChatUiEligible(ctx) && !g_quick_chat_open;
    }
    if (toggle_mode) {
        const bool next_analog = !g_analog_stick;
        g_analog_stick = next_analog;
        SaveLayout();
        g_stick_raw_x = g_stick_raw_y = g_stick_x = g_stick_y = 0.0f;
        if (IsMenuLike(ctx)) {
            std::snprintf(g_mode_toast, sizeof(g_mode_toast),
                          next_analog ? "Menu Controls: Analog Stick" : "Menu Controls: D-Pad");
        } else {
            std::snprintf(g_mode_toast, sizeof(g_mode_toast),
                          next_analog ? "Steering: Analog Stick" : "Steering: Arrow Buttons");
        }
        g_mode_toast_until = NowMs() + 1100u;
    }
    Recount();
}

void KeyEvent(const SDL_KeyboardEvent& k) {
    if (k.scancode == SDL_SCANCODE_AC_BACK || k.scancode == SDL_SCANCODE_ESCAPE) {
        if (!k.down || k.repeat) return;
        std::lock_guard lock(g_lock);
        if (g_advanced_open.load(std::memory_order_relaxed)) {
            g_advanced_open.store(false, std::memory_order_relaxed);
            g_adv_pressed = -1;
            g_fingers.clear();
            return;
        }
        if (k.scancode == SDL_SCANCODE_AC_BACK) {
            if (g_editing) {
                CloseEditor(false);
            } else {
                g_back_until = NowMs() + kBackTapMs;
            }
            return;
        }
    }
    int vk = input::VkOf(k.scancode);
    if (!vk) return;
    input::g_down[size_t(vk)] = k.down;
    if (!k.down) return;
    input::g_keyboard = true;
    input::g_touch = false;
    {
        std::lock_guard lock(g_lock);
        ClearAutoGasLocked();
        StartFadeLocked(0.0f, NowMs());  // External keyboard smoothly fades out touch controls
    }
    if (!k.repeat && input::HudKey(vk)) game::g_hide_hud = !game::g_hide_hud;
    if (vk == VK_BACK) input::OnChar('\b');
    if (vk == VK_RETURN) input::OnChar('\r');
}

// ============================================================================
// Anti-Aliased Proportional Google Roboto Font Atlas (stb_truetype — Zero ImGui!)
// ============================================================================
bool LoadRobotoTtfBytes(std::vector<uint8_t>& out) {
    // 1. Primary: bundled Google Roboto-Bold.ttf inside APK assets (identical across all OEMs)
    size_t sz = 0;
    void* data = SDL_LoadFile("fonts/Roboto-Bold.ttf", &sz);
    if (data && sz > 0) {
        out.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + sz);
        SDL_free(data);
        LOGI("[OK] touch: loaded bundled Roboto-Bold.ttf (%zu bytes)", out.size());
        return true;
    }
    if (data) SDL_free(data);

    // 2. Fallback: Android system Roboto font files
    for (const char* path : {"/system/fonts/Roboto-Bold.ttf", "/system/fonts/Roboto-Medium.ttf",
                             "/system/fonts/Roboto-Regular.ttf"}) {
        std::ifstream f(path, std::ios::binary);
        if (!f) continue;
        out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (!out.empty()) {
            LOGI("[OK] touch: loaded system Roboto font %s (%zu bytes)", path, out.size());
            return true;
        }
    }
    LOGW("touch: failed to load Roboto TTF font");
    return false;
}

void BakeRobotoIntoAtlas(std::vector<uint8_t>& rgba, uint32_t atlas_w, uint32_t atlas_h, uint32_t base_y) {
    std::vector<uint8_t> ttf;
    if (!LoadRobotoTtfBytes(ttf)) return;

    stbtt_fontinfo font{};
    if (!stbtt_InitFont(&font, ttf.data(), stbtt_GetFontOffsetForIndex(ttf.data(), 0))) {
        LOGE("touch: stbtt_InitFont failed on Roboto TTF");
        return;
    }

    constexpr float kFontPx = 64.0f;
    constexpr uint32_t kPad = 4u;
    const float scale = stbtt_ScaleForPixelHeight(&font, kFontPx);

    // Measure capital 'H' vertical bounds for crisp optical centering inside pills & circles
    int hx0 = 0, hy0 = 0, hx1 = 0, hy1 = 0;
    stbtt_GetCodepointBitmapBox(&font, 'H', scale, scale, &hx0, &hy0, &hx1, &hy1);
    if (hy1 > hy0) {
        g_font_cap_center = -0.5f * float(hy0 + hy1) / kFontPx;
    } else {
        g_font_cap_center = 0.36f;
    }

    uint32_t cur_x = kPad;
    uint32_t cur_y = base_y + kPad;
    uint32_t row_h = 0u;
    int baked = 0;

    for (uint32_t g = 0; g < 95u; ++g) {
        g_font_uv[g] = GlyphUv{};
        const int ch = int(32u + g);
        int adv_w = 0, lsb = 0;
        stbtt_GetCodepointHMetrics(&font, ch, &adv_w, &lsb);
        g_font_uv[g].adv = float(adv_w) * scale / kFontPx;

        if (ch == ' ') continue;

        int bw = 0, bh = 0, xoff = 0, yoff = 0;
        unsigned char* bmp = stbtt_GetCodepointBitmap(&font, 0.0f, scale, ch, &bw, &bh, &xoff, &yoff);
        if (!bmp || bw <= 0 || bh <= 0) {
            if (bmp) stbtt_FreeBitmap(bmp, nullptr);
            continue;
        }

        if (cur_x + uint32_t(bw) + kPad > atlas_w) {
            cur_x = kPad;
            cur_y += row_h + kPad;
            row_h = 0u;
        }
        if (cur_y + uint32_t(bh) + kPad > atlas_h) {
            stbtt_FreeBitmap(bmp, nullptr);
            LOGE("touch: Roboto atlas overflow at ASCII %d", ch);
            break;
        }

        for (int y = 0; y < bh; ++y) {
            uint8_t* dst = &rgba[(size_t(cur_y + uint32_t(y)) * atlas_w + cur_x) * 4u];
            const unsigned char* src_row = bmp + size_t(y) * size_t(bw);
            for (int x = 0; x < bw; ++x) {
                dst[x * 4 + 0] = 255u;
                dst[x * 4 + 1] = 255u;
                dst[x * 4 + 2] = 255u;
                dst[x * 4 + 3] = src_row[x];
            }
        }
        stbtt_FreeBitmap(bmp, nullptr);

        g_font_uv[g] = GlyphUv{
            float(cur_x) / float(atlas_w),
            float(cur_y) / float(atlas_h),
            float(cur_x + uint32_t(bw)) / float(atlas_w),
            float(cur_y + uint32_t(bh)) / float(atlas_h),
            float(xoff) / kFontPx,
            float(yoff) / kFontPx,
            float(bw) / kFontPx,
            float(bh) / kFontPx,
            float(adv_w) * scale / kFontPx,
            true,
        };
        cur_x += uint32_t(bw) + kPad;
        row_h = std::max(row_h, uint32_t(bh));
        ++baked;
    }
    LOGI("[OK] touch: baked %d anti-aliased Roboto glyphs into atlas (y=%u..%u)", baked, base_y, cur_y + row_h);
}

void EmitPanel(std::vector<Quad>& out, float x0, float y0, float x1, float y1,
               float r, float g, float b, float a, float radius_px,
               float border_px = 0.0f, float br = 1.0f, float bg = 1.0f, float bb = 1.0f, float ba = 0.0f) {
    out.push_back(Quad{x0, y0, x1, y1, 0, 0, 1, 1, r, g, b, a, radius_px, border_px, br, bg, bb, ba, 1u});
}

void EmitRing(std::vector<Quad>& out, float cx, float cy, float radius_px, float thickness_px, float progress,
              float r, float g, float b, float a, float br, float bg, float bb, float ba) {
    out.push_back(Quad{cx - radius_px, cy - radius_px, cx + radius_px, cy + radius_px,
                       0, 0, 1, 1, r, g, b, a, progress, thickness_px, br, bg, bb, ba, 2u});
}

// Soft radial glow halo + expanding ripple ring + glowing hug ring around a highlighted button.
// Returns the outer halo radius so callers (e.g. callout cards) can clear the glow cleanly.
float EmitButtonFlashEffect(std::vector<Quad>& out, float cx, float cy, float rad, float screen_h,
                            uint64_t now, float ar, float ag, float ab, float alpha) {
    const float pulse = 0.5f + 0.5f * std::sin(float(now % 6283u) * 0.007f);
    const float ripple = float(now % 1100u) / 1100.0f;

    const float halo_r = rad * (1.32f + 0.08f * pulse);
    EmitPanel(out, cx - halo_r, cy - halo_r, cx + halo_r, cy + halo_r,
              ar, ag, ab, (0.20f + 0.12f * pulse) * alpha, halo_r);

    const float rip_r = rad * (1.10f + 0.48f * ripple);
    EmitRing(out, cx, cy, rip_r, std::max(3.0f, screen_h * 0.006f), 1.0f,
             ar, ag, ab, (1.0f - ripple) * 0.85f * alpha,
             ar, ag, ab, 0.0f);

    const float ring_r = rad * (1.10f + 0.05f * pulse);
    EmitRing(out, cx, cy, ring_r, std::max(4.0f, screen_h * 0.0085f), 1.0f,
             ar, ag, ab, 0.98f * alpha,
             1.0f, 1.0f, 1.0f, 0.18f * alpha);

    return halo_r;
}

float MeasureTextWidth(float line_h, const char* text) {
    if (!text || !text[0] || !g_skin_ready.load(std::memory_order_relaxed)) return 0.0f;
    const size_t len = std::strlen(text);
    const float tracking = line_h * 0.015f;
    float total_w = 0.0f;
    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = static_cast<unsigned char>(text[i]);
        if (ch < 32u || ch > 126u) ch = ' ';
        const GlyphUv& uv = g_font_uv[ch - 32u];
        total_w += uv.adv * line_h + ((i + 1u < len) ? tracking : 0.0f);
    }
    return total_w;
}

void EmitTextCentered(std::vector<Quad>& out, float cx, float cy, float line_h,
                      float r, float g, float b, float a, const char* text) {
    if (!text || !text[0] || !g_skin_ready.load(std::memory_order_relaxed)) return;
    const size_t len = std::strlen(text);
    const float tracking = line_h * 0.015f;
    const float total_w = MeasureTextWidth(line_h, text);
    float x = cx - total_w * 0.5f;
    const float baseline_y = cy + g_font_cap_center * line_h;
    for (size_t i = 0; i < len; ++i) {
        unsigned char ch = static_cast<unsigned char>(text[i]);
        if (ch < 32u || ch > 126u) ch = ' ';
        const GlyphUv& uv = g_font_uv[ch - 32u];
        if (ch != ' ' && uv.valid) {
            const float gx0 = x + uv.xoff * line_h;
            const float gy0 = baseline_y + uv.yoff * line_h;
            const float gx1 = gx0 + uv.w * line_h;
            const float gy1 = gy0 + uv.h * line_h;
            out.push_back(Quad{gx0, gy0, gx1, gy1, uv.u0, uv.v0, uv.u1, uv.v1,
                               r, g, b, a, 0, 0, 0, 0, 0, 0, 0u});
        }
        x += uv.adv * line_h + tracking;
    }
}

void EmitTextRight(std::vector<Quad>& out, float rx, float cy, float line_h,
                   float r, float g, float b, float a, const char* text) {
    if (!text || !text[0] || !g_skin_ready.load(std::memory_order_relaxed)) return;
    const float total_w = MeasureTextWidth(line_h, text);
    EmitTextCentered(out, rx - total_w * 0.5f, cy, line_h, r, g, b, a, text);
}

void EmitTextLeft(std::vector<Quad>& out, float lx, float cy, float line_h,
                  float r, float g, float b, float a, const char* text) {
    if (!text || !text[0] || !g_skin_ready.load(std::memory_order_relaxed)) return;
    const float total_w = MeasureTextWidth(line_h, text);
    EmitTextCentered(out, lx + total_w * 0.5f, cy, line_h, r, g, b, a, text);
}

std::string TruncateTextToWidth(float line_h, const std::string& text, float max_w, bool keep_tail = false) {
    if (text.empty() || max_w <= 10.0f) return text;
    if (MeasureTextWidth(line_h, text.c_str()) <= max_w) return text;
    const std::string ell = "...";
    if (keep_tail) {
        for (size_t cut = 1; cut < text.size(); ++cut) {
            std::string cand = ell + text.substr(cut);
            if (MeasureTextWidth(line_h, cand.c_str()) <= max_w) return cand;
        }
        return ell;
    }
    for (size_t len = text.size(); len > 0; --len) {
        std::string cand = text.substr(0, len) + ell;
        if (MeasureTextWidth(line_h, cand.c_str()) <= max_w) return cand;
    }
    return ell;
}

void EmitAdvancedOptionsOverlay(std::vector<Quad>& out, float w, float h, uint64_t now_ms) {
    if (!g_skin_ready.load(std::memory_order_relaxed)) return;
    const AdvLayout L = ComputeAdvancedLayout(w, h);
    const vkdrv::DriverRuntimeStatus st = vkdrv::GetStatus();
    const bool has_pkg = st.pending_cfg.HasPackage();
    const float pulse = 0.5f + 0.5f * std::sin(float(now_ms % 1800u) * (6.283185f / 1800.0f));

    // Exact nfsu2.xyz design tokens:
    // --bg #0d0d0d, --frame #171717, --panel #262626, --field #121212, --line/#rim #3a3a3a, --edge #8a8a8a
    // --text #ffffff, --muted #c4c4c4, --lime #c8f088, --lime-fill #404038, --bad #ff8a80, --warn #ffd36e
    constexpr float kFrameR = 0.090f, kFrameG = 0.090f, kFrameB = 0.090f;
    constexpr float kPanelR = 0.149f, kPanelG = 0.149f, kPanelB = 0.149f;
    constexpr float kFieldR = 0.071f, kFieldG = 0.071f, kFieldB = 0.071f;
    constexpr float kLineR  = 0.227f, kLineG  = 0.227f, kLineB  = 0.227f;
    constexpr float kEdgeR  = 0.541f, kEdgeG  = 0.541f, kEdgeB  = 0.541f;
    constexpr float kMuteR  = 0.769f, kMuteG  = 0.769f, kMuteB  = 0.769f;
    constexpr float kLimeR  = 0.784f, kLimeG  = 0.941f, kLimeB  = 0.533f;
    constexpr float kLFillR = 0.251f, kLFillG = 0.251f, kLFillB = 0.220f;
    constexpr float kBadR   = 1.000f, kBadG   = 0.541f, kBadB   = 0.502f;
    constexpr float kWarnR  = 1.000f, kWarnG  = 0.827f, kWarnB  = 0.431f;

    const float panel_rad = 12.0f;
    const float ctl_rad = 8.0f;

    // 1. Matte obsidian backdrop (#0d0d0d)
    EmitPanel(out, 0, 0, w, h, 0.051f, 0.051f, 0.051f, 0.88f, 0.0f);

    // 2. Top Header Frame (.top: #171717, radius 12px)
    EmitPanel(out, L.top_bar.x0, L.top_bar.y0, L.top_bar.x1, L.top_bar.y1,
              kFrameR, kFrameG, kFrameB, 0.99f, panel_rad, 1.0f, kLineR, kLineG, kLineB, 0.60f);

    const float title_h = std::clamp(L.top_bar.H() * 0.34f, 18.0f, 28.0f);
    const float sub_h = std::clamp(L.top_bar.H() * 0.20f, 11.0f, 15.5f);
    EmitTextLeft(out, L.top_bar.x0 + L.pad, L.top_bar.Cy() - sub_h * 0.54f, title_h,
                 1.0f, 1.0f, 1.0f, 1.0f, "Advanced Options");
    EmitTextLeft(out, L.top_bar.x0 + L.pad, L.top_bar.Cy() + title_h * 0.52f, sub_h,
                 kMuteR, kMuteG, kMuteB, 0.92f, "MC3D Remix  |  Vulkan Driver Manager");

    // Status pill beside Close button (.beta-mark style)
    const char* badge_txt = st.active_is_custom
        ? "Custom Active"
        : ((st.custom_load_failed || st.auto_fallback_crash_guard) ? "Fallback Stock" : "System Stock");
    const float badge_h = std::clamp(L.top_bar.H() * 0.21f, 11.5f, 15.5f);
    const float badge_w = MeasureTextWidth(badge_h, badge_txt) + 24.0f;
    const float bx1 = L.btn[5].x0 - 12.0f;
    const float bx0 = bx1 - badge_w;
    const float b_br = st.active_is_custom ? kLimeR : (st.custom_load_failed ? kWarnR : kLineR);
    const float b_bg = st.active_is_custom ? kLimeG : (st.custom_load_failed ? kWarnG : kLineG);
    const float b_bb = st.active_is_custom ? kLimeB : (st.custom_load_failed ? kWarnB : kLineB);
    EmitPanel(out, bx0, L.top_bar.Cy() - badge_h * 0.95f, bx1, L.top_bar.Cy() + badge_h * 0.95f,
              st.active_is_custom ? kLFillR : kFieldR,
              st.active_is_custom ? kLFillG : kFieldG,
              st.active_is_custom ? kLFillB : kFieldB,
              0.98f, ctl_rad, 1.5f, b_br, b_bg, b_bb, 0.85f);
    EmitTextCentered(out, (bx0 + bx1) * 0.5f, L.top_bar.Cy(), badge_h,
                     st.active_is_custom ? kLimeR : (st.custom_load_failed ? kWarnR : kMuteR),
                     st.active_is_custom ? kLimeG : (st.custom_load_failed ? kWarnG : kMuteG),
                     st.active_is_custom ? kLimeB : (st.custom_load_failed ? kWarnB : kMuteB),
                     1.0f, badge_txt);

    // Top-right Close button (.btn: #121212, 2px solid #3a3a3a, radius 8px)
    {
        const AdvRect& rc = L.btn[5];
        const bool foc = (g_adv_focus == 5);
        const bool prs = (g_adv_pressed == 5);
        EmitPanel(out, rc.x0, rc.y0, rc.x1, rc.y1,
                  prs ? kPanelR : kFieldR, prs ? kPanelG : kFieldG, prs ? kPanelB : kFieldB,
                  0.98f, ctl_rad, 2.0f,
                  foc ? kLimeR : (prs ? kEdgeR : kLineR),
                  foc ? kLimeG : (prs ? kEdgeG : kLineG),
                  foc ? kLimeB : (prs ? kEdgeB : kLineB), 1.0f);
        const float lh = std::clamp(rc.H() * 0.38f, 13.0f, 18.0f);
        EmitTextCentered(out, rc.Cx(), rc.Cy(), lh,
                         foc ? kLimeR : 1.0f, foc ? kLimeG : 1.0f, foc ? kLimeB : 1.0f, 1.0f, "Close");
    }

    // 3. Left Sidebar Nav Panel (.panel.page-nav: #262626, radius 12px)
    EmitPanel(out, L.side_panel.x0, L.side_panel.y0, L.side_panel.x1, L.side_panel.y1,
              kPanelR, kPanelG, kPanelB, 0.99f, panel_rad);

    const char* tab_labels[2] = {"Driver", "Status"};
    for (int i = 0; i < 2; ++i) {
        const AdvRect& tc = L.tab[i];
        const bool active = (g_adv_tab == i);
        const bool prs = (g_adv_pressed == (6 + i));
        if (active || prs) {
            EmitPanel(out, tc.x0, tc.y0, tc.x1, tc.y1,
                      active ? kLFillR : kFieldR,
                      active ? kLFillG : kFieldG,
                      active ? kLFillB : kFieldB,
                      0.98f, ctl_rad, active ? 1.5f : 1.0f,
                      active ? kLimeR : kLineR, active ? kLimeG : kLineG, active ? kLimeB : kLineB,
                      active ? 0.55f : 0.65f);
        }
        const float th = std::clamp(tc.H() * 0.42f, 15.0f, 22.0f);
        EmitTextLeft(out, tc.x0 + 14.0f, tc.Cy(), th,
                     active ? kLimeR : kMuteR, active ? kLimeG : kMuteG, active ? kLimeB : kMuteB,
                     1.0f, tab_labels[i]);
    }

    // Compact live summary footer inside sidebar (.pad-live style box at bottom of sidebar)
    {
        const float np = std::clamp(L.pad * 0.55f, 8.0f, 14.0f);
        const float box_h = std::clamp(L.side_panel.H() * 0.34f, 86.0f, 148.0f);
        const AdvRect box = {L.side_panel.x0 + np, L.side_panel.y1 - np - box_h,
                             L.side_panel.x1 - np, L.side_panel.y1 - np};
        EmitPanel(out, box.x0, box.y0, box.x1, box.y1,
                  kFieldR, kFieldG, kFieldB, 0.98f, ctl_rad, 1.5f,
                  st.active_is_custom ? kLimeR : kLineR,
                  st.active_is_custom ? kLimeG : kLineG,
                  st.active_is_custom ? kLimeB : kLineB, 0.70f);
        const float mw = box.W() - 20.0f;
        const float kh = std::clamp(box_h * 0.115f, 10.0f, 13.0f);
        const float vh = std::clamp(box_h * 0.145f, 11.5f, 15.5f);
        const std::string gpu_short = TruncateTextToWidth(vh, st.gpu_name.empty() ? "Detecting GPU..." : st.gpu_name, mw, false);
        const std::string api_short = TruncateTextToWidth(kh, st.vk_api_str.empty() ? "Vulkan" : st.vk_api_str, mw, false);
        const std::string drv_short = TruncateTextToWidth(
            kh, st.vk_driver_name.empty() ? st.active_loader_mode : st.vk_driver_name, mw, false);

        EmitTextLeft(out, box.x0 + 10.0f, box.y0 + box_h * 0.18f, kh, kMuteR, kMuteG, kMuteB, 0.85f, "ACTIVE GPU");
        EmitTextLeft(out, box.x0 + 10.0f, box.y0 + box_h * 0.42f, vh, 1.0f, 1.0f, 1.0f, 1.0f, gpu_short.c_str());
        EmitTextLeft(out, box.x0 + 10.0f, box.y0 + box_h * 0.66f, kh,
                     st.active_is_custom ? kLimeR : kMuteR,
                     st.active_is_custom ? kLimeG : kMuteG,
                     st.active_is_custom ? kLimeB : kMuteB, 0.96f, drv_short.c_str());
        EmitTextLeft(out, box.x0 + 10.0f, box.y0 + box_h * 0.85f, kh, kEdgeR, kEdgeG, kEdgeB, 0.95f, api_short.c_str());
    }

    // 4. Right Main Content Panel (.panel: #262626, radius 12px)
    EmitPanel(out, L.main_panel.x0, L.main_panel.y0, L.main_panel.x1, L.main_panel.y1,
              kPanelR, kPanelG, kPanelB, 0.99f, panel_rad);

    const float mx0 = L.main_panel.x0 + L.pad;
    const float mx1 = L.main_panel.x1 - L.pad;
    const float mw = mx1 - mx0;
    const float head_h = std::clamp(L.main_panel.H() * 0.17f, 48.0f, 72.0f);
    const float head_y0 = L.main_panel.y0 + L.pad * 0.65f;
    const float h2_h = std::clamp(head_h * 0.42f, 18.0f, 26.0f);
    const float hint_h = std::clamp(head_h * 0.24f, 11.5f, 15.0f);

    if (g_adv_tab == 0) {
        // ---- TAB 0: DRIVER ----
        EmitTextLeft(out, mx0, head_y0 + head_h * 0.30f, h2_h, 1.0f, 1.0f, 1.0f, 1.0f, "Vulkan Driver");
        EmitTextLeft(out, mx0, head_y0 + head_h * 0.74f, hint_h, kMuteR, kMuteG, kMuteB, 0.90f,
                     "Drivers save to mc3dr/drivers  -  delete folder anytime to revert to Stock.");

        const float lbl_h = std::clamp(L.row[0].H() * 0.22f, 14.0f, 19.0f);
        const float help_h = std::clamp(L.row[0].H() * 0.16f, 11.0f, 14.5f);

        // Hairline .set dividers (#3a3a3a)
        for (int i = 0; i < 3; ++i) {
            EmitPanel(out, mx0, L.row[i].y0, mx1, L.row[i].y0 + 1.2f, kLineR, kLineG, kLineB, 0.90f, 0.0f);
        }

        // Row 0: Driver Mode ([ System | Custom ] .game-switch pill)
        {
            const float text_w = (L.seg_track.x0 - mx0) - 16.0f;
            EmitTextLeft(out, mx0, L.row[0].Cy() - help_h * 0.62f, lbl_h, 1.0f, 1.0f, 1.0f, 1.0f, "Driver Mode");
            const std::string h0 = TruncateTextToWidth(help_h, "Switch between Stock System and Custom Vulkan driver", text_w, false);
            EmitTextLeft(out, mx0, L.row[0].Cy() + lbl_h * 0.60f, help_h, kMuteR, kMuteG, kMuteB, 0.88f, h0.c_str());

            EmitPanel(out, L.seg_track.x0, L.seg_track.y0, L.seg_track.x1, L.seg_track.y1,
                      kFieldR, kFieldG, kFieldB, 0.98f, ctl_rad, 2.0f, kLineR, kLineG, kLineB, 1.0f);

            auto draw_pill = [&](int idx, const char* label, bool selected, bool enabled) {
                const AdvRect& rc = L.btn[idx];
                const bool foc = (g_adv_focus == idx);
                const bool prs = (g_adv_pressed == idx);
                if (selected || foc || prs) {
                    EmitPanel(out, rc.x0, rc.y0, rc.x1, rc.y1,
                              selected ? kLFillR : kPanelR,
                              selected ? kLFillG : kPanelG,
                              selected ? kLFillB : kPanelB,
                              selected ? 0.98f : 0.70f, 5.0f,
                              foc ? 2.0f : 0.0f, kLimeR, kLimeG, kLimeB, foc ? 0.95f : 0.0f);
                }
                const float ph = std::clamp(rc.H() * 0.42f, 13.0f, 17.5f);
                const float alpha = !enabled ? 0.40f : 1.0f;
                EmitTextCentered(out, rc.Cx(), rc.Cy(), ph,
                                 selected ? kLimeR : kMuteR,
                                 selected ? kLimeG : kMuteG,
                                 selected ? kLimeB : kMuteB,
                                 alpha, label);
            };
            draw_pill(0, "System", !st.pending_cfg.use_custom, true);
            draw_pill(1, "Custom", st.pending_cfg.use_custom, has_pkg);
        }

        // Row 1: Custom Driver Package (Import .zip + Delete)
        {
            const float text_w = (L.btn[2].x0 - mx0) - 16.0f;
            EmitTextLeft(out, mx0, L.row[1].Cy() - help_h * 0.62f, lbl_h, 1.0f, 1.0f, 1.0f, 1.0f, "Custom Driver");
            std::string pkg_desc = "None saved - import Turnip, PanVK, Xclipse, or Layer .zip";
            if (has_pkg) {
                pkg_desc = !st.pending_cfg.driver_name.empty()
                    ? st.pending_cfg.driver_name
                    : (!st.pending_cfg.library_name.empty() ? st.pending_cfg.library_name : st.pending_cfg.layer_names);
                if (!st.pending_cfg.driver_version.empty() &&
                    pkg_desc.find(st.pending_cfg.driver_version) == std::string::npos) {
                    pkg_desc += " " + st.pending_cfg.driver_version;
                }
            }
            const std::string h1 = TruncateTextToWidth(help_h, pkg_desc, text_w, false);
            EmitTextLeft(out, mx0, L.row[1].Cy() + lbl_h * 0.60f, help_h,
                         has_pkg ? kLimeR : kMuteR, has_pkg ? kLimeG : kMuteG, has_pkg ? kLimeB : kMuteB,
                         0.92f, h1.c_str());

            // Import .zip button (.btn with lime rim)
            {
                const AdvRect& rc = L.btn[2];
                const bool foc = (g_adv_focus == 2);
                const bool prs = (g_adv_pressed == 2);
                EmitPanel(out, rc.x0, rc.y0, rc.x1, rc.y1,
                          prs ? kLFillR : kFieldR, prs ? kLFillG : kFieldG, prs ? kLFillB : kFieldB,
                          0.98f, ctl_rad, 2.0f,
                          (foc || prs) ? kLimeR : kEdgeR,
                          (foc || prs) ? kLimeG : kEdgeG,
                          (foc || prs) ? kLimeB : kEdgeB, 1.0f);
                const float bh = std::clamp(rc.H() * 0.38f, 13.0f, 17.5f);
                EmitTextCentered(out, rc.Cx(), rc.Cy(), bh,
                                 (foc || prs) ? kLimeR : 1.0f,
                                 (foc || prs) ? kLimeG : 1.0f,
                                 (foc || prs) ? kLimeB : 1.0f, 1.0f, "Import .zip");
            }
            // Delete button (.btn with coral border when enabled)
            {
                const AdvRect& rc = L.btn[3];
                const bool foc = (g_adv_focus == 3);
                const bool prs = (g_adv_pressed == 3);
                const float alpha = has_pkg ? 1.0f : 0.40f;
                EmitPanel(out, rc.x0, rc.y0, rc.x1, rc.y1,
                          (has_pkg && prs) ? 0.24f : kFieldR,
                          (has_pkg && prs) ? 0.10f : kFieldG,
                          (has_pkg && prs) ? 0.10f : kFieldB,
                          has_pkg ? 0.98f : 0.65f, ctl_rad, 2.0f,
                          foc ? kLimeR : (has_pkg ? kBadR : kLineR),
                          foc ? kLimeG : (has_pkg ? kBadG : kLineG),
                          foc ? kLimeB : (has_pkg ? kBadB : kLineB),
                          has_pkg ? 0.85f : 0.45f);
                const float bh = std::clamp(rc.H() * 0.38f, 13.0f, 17.5f);
                EmitTextCentered(out, rc.Cx(), rc.Cy(), bh,
                                 has_pkg ? kBadR : kMuteR, has_pkg ? kBadG : kMuteG, has_pkg ? kBadB : kMuteB,
                                 alpha, "Delete");
            }
        }

        // Row 2: Apply & Restart + live status/notice
        {
            const float text_w = (L.btn[4].x0 - mx0) - 16.0f;
            EmitTextLeft(out, mx0, L.row[2].Cy() - help_h * 0.62f, lbl_h, 1.0f, 1.0f, 1.0f, 1.0f, "Apply Changes");

            std::string note = "Restarts app cleanly to load selected Vulkan driver";
            float nr = kMuteR, ng = kMuteG, nb = kMuteB;
            if (!st.last_error.empty()) {
                note = st.last_error;
                nr = kBadR; ng = kBadG; nb = kBadB;
            } else if (!st.last_import_notice.empty()) {
                note = st.last_import_notice;
                nr = kLimeR; ng = kLimeG; nb = kLimeB;
            } else if (st.pending_restart) {
                note = "Pending driver change - tap Apply & Restart";
                nr = kWarnR; ng = kWarnG; nb = kWarnB;
            }
            const std::string h2 = TruncateTextToWidth(help_h, note, text_w, false);
            EmitTextLeft(out, mx0, L.row[2].Cy() + lbl_h * 0.60f, help_h, nr, ng, nb, 0.96f, h2.c_str());

            const AdvRect& rc = L.btn[4];
            const bool foc = (g_adv_focus == 4);
            const bool prs = (g_adv_pressed == 4);
            const bool hi = st.pending_restart;
            EmitPanel(out, rc.x0, rc.y0, rc.x1, rc.y1,
                      hi ? (prs ? 0.32f : kLFillR) : (prs ? kPanelR : kFieldR),
                      hi ? (prs ? 0.35f : kLFillG) : (prs ? kPanelG : kFieldG),
                      hi ? (prs ? 0.28f : kLFillB) : (prs ? kPanelB : kFieldB),
                      0.98f, ctl_rad, (foc || hi) ? 2.2f : 2.0f,
                      (foc || hi) ? kLimeR : kEdgeR,
                      (foc || hi) ? kLimeG : kEdgeG,
                      (foc || hi) ? kLimeB : kEdgeB,
                      hi ? (0.72f + 0.28f * pulse) : 0.90f);
            const float bh = std::clamp(rc.H() * 0.40f, 14.0f, 19.0f);
            EmitTextCentered(out, rc.Cx(), rc.Cy(), bh,
                             (hi || foc) ? kLimeR : 1.0f,
                             (hi || foc) ? kLimeG : 1.0f,
                             (hi || foc) ? kLimeB : 1.0f, 1.0f,
                             hi ? "Apply & Restart *" : "Apply & Restart");
        }
    } else {
        // ---- TAB 1: STATUS / DIAGNOSTICS ----
        EmitTextLeft(out, mx0, head_y0 + head_h * 0.30f, h2_h, 1.0f, 1.0f, 1.0f, 1.0f, "Driver Diagnostics");
        EmitTextLeft(out, mx0, head_y0 + head_h * 0.74f, hint_h, kMuteR, kMuteG, kMuteB, 0.90f,
                     "Runtime Vulkan device telemetry & diagnostic log paths.");

        const float rows_y0 = head_y0 + head_h;
        const float rows_y1 = L.main_panel.y1 - L.pad * 0.75f;
        const float rstep = (rows_y1 - rows_y0) / 5.0f;
        const float kh = std::clamp(rstep * 0.30f, 13.0f, 17.5f);
        const float vh = std::clamp(rstep * 0.28f, 12.5f, 16.5f);
        const float max_vw = mw * 0.66f;

        std::string gpu_s = st.gpu_name.empty() ? "Unknown" : st.gpu_name;
        if (!st.vk_api_str.empty()) gpu_s += " (" + st.vk_api_str + ")";
        std::string ldr_s = st.active_loader_mode.empty() ? "System (Stock)" : st.active_loader_mode;
        if (!st.vk_driver_name.empty()) ldr_s += " - " + st.vk_driver_name;
        std::string drv_info = st.vk_driver_info.empty() ? "-" : st.vk_driver_info;
        std::string src_s = st.pending_cfg.source_dir.empty()
            ? (st.user_drivers_dir.empty() ? "/storage/emulated/0/mc3dr/drivers" : st.user_drivers_dir)
            : st.pending_cfg.source_dir;
        std::string log_s = st.driver_log_path.empty() ? "/sdcard/mc3dr/driver_log.txt" : st.driver_log_path;

        auto draw_stat = [&](int i, const char* key, const std::string& val,
                             float vr, float vg, float vb, bool keep_tail) {
            const float y0 = rows_y0 + rstep * float(i);
            const float cy = y0 + rstep * 0.5f;
            EmitPanel(out, mx0, y0, mx1, y0 + 1.2f, kLineR, kLineG, kLineB, 0.90f, 0.0f);
            EmitTextLeft(out, mx0, cy, kh, kMuteR, kMuteG, kMuteB, 0.96f, key);
            const std::string clip = TruncateTextToWidth(vh, val, max_vw, keep_tail);
            EmitTextRight(out, mx1, cy, vh, vr, vg, vb, 1.0f, clip.c_str());
        };

        draw_stat(0, "GPU & API", gpu_s, 1.0f, 1.0f, 1.0f, false);
        draw_stat(1, "Active Loader", ldr_s,
                  st.active_is_custom ? kLimeR : (st.custom_load_failed ? kWarnR : 1.0f),
                  st.active_is_custom ? kLimeG : (st.custom_load_failed ? kWarnG : 1.0f),
                  st.active_is_custom ? kLimeB : (st.custom_load_failed ? kWarnB : 1.0f), false);
        draw_stat(2, "Driver Build", drv_info, kMuteR, kMuteG, kMuteB, false);
        draw_stat(3, "Drivers Folder", src_s, kLimeR, kLimeG, kLimeB, true);
        draw_stat(4, "Driver Log", log_s, kMuteR, kMuteG, kMuteB, true);
    }
}

// Server Status renders natively inside MC3 via sub_000EAE40 (options_menu_hook.cpp).

void EmitVerifyFilesOverlay(std::vector<Quad>& out, float w, float h, uint64_t now_ms) {
    if (!g_skin_ready.load(std::memory_order_relaxed)) return;
    const host::VerifyStatusSnapshot st = host::GetVerifyStatus();

    // Options -> Verify Files renders 100% natively inside MC3's menu pass (DrawNativeVerifyFilesScreen);
    // never draw an overlay box while the native Verify Files screen is open!
    if (st.screen_open) return;

    const char* state_label = "IDLE";
    float sr = 0.78f, sg = 0.80f, sb = 0.84f;
    if (st.state == 1) {
        state_label = "CONNECTING TO SERVER";
        sr = 0.98f; sg = 0.82f; sb = 0.36f;
    } else if (st.state == 2) {
        state_label = "VERIFYING FILES";
        sr = 0.50f; sg = 0.84f; sb = 1.00f;
    } else if (st.state == 3) {
        state_label = "DOWNLOADING MISSING";
        sr = 0.42f; sg = 0.95f; sb = 0.65f;
    } else if (st.state == 4) {
        state_label = (st.repaired_files > 0) ? "REPAIRED OK" : "ALL FILES VERIFIED";
        sr = 0.45f; sg = 0.98f; sb = 0.62f;
    } else if (st.state == 5) {
        state_label = "FAILED";
        sr = 0.98f; sg = 0.44f; sb = 0.44f;
    }

    // Compact background status line while verifying/downloading in background (or 6s after finish)
    const bool active = (st.state >= 1 && st.state <= 3);
    const bool recent_done = (st.state == 4 || st.state == 5) &&
                             st.updated_ms > 0ull && now_ms >= st.updated_ms &&
                             (now_ms - st.updated_ms) < 6000ull;
    if (!active && !recent_done) return;

    char banner[160]{};
    if (st.state == 1) {
        std::snprintf(banner, sizeof(banner), "VERIFY FILES: CONNECTING TO SERVER...");
    } else if (st.state == 2) {
        std::snprintf(banner, sizeof(banner), "VERIFYING FILES: %d / %d", st.checked_files, st.total_files);
    } else if (st.state == 3) {
        const int pct = st.bytes_total > 0ull
                            ? std::clamp(int(double(st.bytes_done) * 100.0 / double(st.bytes_total)), 0, 100)
                            : 0;
        std::snprintf(banner, sizeof(banner), "DOWNLOADING MISSING FILES: %d%% (%d/%d) %.1f MB/S",
                      pct, st.repaired_files, st.missing_files, double(st.speed_mbps));
    } else if (!st.message.empty()) {
        std::snprintf(banner, sizeof(banner), "VERIFY FILES: %s", st.message.c_str());
    } else {
        std::snprintf(banner, sizeof(banner), "VERIFY FILES: %s", state_label);
    }

    const float s = UiScale(w, h);
    const float th = std::clamp(11.0f * s, 13.0f, h * 0.024f);
    const float tx = 14.0f * s;
    const float ty = h - 18.0f * s;
    EmitTextLeft(out, tx + 1.2f, ty + 1.2f, th, 0.0f, 0.0f, 0.0f, 0.85f, banner);
    EmitTextLeft(out, tx, ty, th, sr, sg, sb, 0.96f, banner);
}

void EmitDisplayLogsOverlay(std::vector<Quad>& out, float w, float h, bool touch_visible) {
    const uint32_t mode = game::Opt().display_logs;
    if (mode == 0u || !g_skin_ready.load(std::memory_order_relaxed)) return;

    const host::DisplayLogsSnapshot snap = host::GetDisplayLogs();
    const float s = UiScale(w, h);
    const float line_h = std::clamp((mode >= 3u ? 10.0f : 11.0f) * s, 13.0f, h * 0.025f);
    const float line_gap = line_h * 0.32f;
    const float pad_h = 8.0f * s;
    const float pad_v = 5.0f * s;

    char lines[6][256] = {};
    int line_count = 0;
    const int fps_i = std::max(0, int(std::lround(snap.fps)));
    const int p1_i = std::max(0, int(std::lround(snap.p1_low_fps)));
    const int cpu_i = std::clamp(int(std::lround(snap.cpu_percent)), 0, 100);
    const int gpu_i = std::clamp(int(std::lround(snap.gpu_percent)), 0, 100);

    char vert_buf[32] = {};
    if (snap.vertices >= 1000000ull) {
        std::snprintf(vert_buf, sizeof(vert_buf), "%.2fM", double(snap.vertices) / 1000000.0);
    } else if (snap.vertices >= 1000ull) {
        std::snprintf(vert_buf, sizeof(vert_buf), "%.1fK", double(snap.vertices) / 1000.0);
    } else {
        std::snprintf(vert_buf, sizeof(vert_buf), "%llu", (unsigned long long)snap.vertices);
    }
    const char* app_ver = (snap.app_version && snap.app_version[0]) ? snap.app_version : "1.0";
    const char* dev_name = (snap.device_name && snap.device_name[0]) ? snap.device_name : "Android";
    const char* cpu_name = (snap.cpu_name && snap.cpu_name[0]) ? snap.cpu_name : "ARM64";
    const char* gpu_name = (snap.gpu_name && snap.gpu_name[0]) ? snap.gpu_name : "Vulkan";

    if (mode == 1u) {
        // Minimal: FPS, CPU, GPU
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "FPS: %d (%.1f ms)  |  CPU: %d%%  |  GPU: %d%%",
                      fps_i, double(snap.frame_ms), cpu_i, gpu_i);
    } else if (mode == 2u) {
        // Full: FPS/CPU/GPU, App Version + Vertex, Device/CPU/GPU
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "FPS: %d (%.1f ms)  |  CPU: %d%%  |  GPU: %d%%",
                      fps_i, double(snap.frame_ms), cpu_i, gpu_i);
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "v%s  |  Vertex: %s", app_ver, vert_buf);
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "%s, %s, %s", dev_name, cpu_name, gpu_name);
    } else {
        // Debug: Full + 1% Low, Res/AA, Draws/Verts/Cull, RAM/Tex/Obj, Temp, Build/Vulkan/Android
        const uint32_t aa = game::Opt().anti_aliasing;
        const char* aa_name = (aa == 4u) ? "SSAA" : (aa == 2u || aa == 3u) ? "MSAA" : (aa == 1u) ? "FXAA" : "Off";
        const char* commit = (snap.build_commit && snap.build_commit[0]) ? snap.build_commit : "dev";
        const char* vk_api = (snap.vulkan_api && snap.vulkan_api[0]) ? snap.vulkan_api : "Vulkan";
        const char* and_ver = (snap.android_ver && snap.android_ver[0]) ? snap.android_ver : "Android";

        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "FPS: %d (%.1f ms)  |  1%% Low: %d  |  CPU: %d%%  |  GPU: %d%%",
                      fps_i, double(snap.frame_ms), p1_i, cpu_i, gpu_i);
        if (snap.temp_c > 0.0f) {
            std::snprintf(lines[line_count++], sizeof(lines[0]),
                          "Res: %u%% (%ux%u)  |  AA: %s  |  Temp: %.1fC",
                          snap.render_pct, snap.render_w, snap.render_h, aa_name, double(snap.temp_c));
        } else {
            std::snprintf(lines[line_count++], sizeof(lines[0]),
                          "Res: %u%% (%ux%u)  |  AA: %s",
                          snap.render_pct, snap.render_w, snap.render_h, aa_name);
        }
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "Draws: %u  |  Verts: %s  |  Cull: %u",
                      snap.draws, vert_buf, snap.culled);
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "RAM: %u / %u MB  |  Tex: %u  |  Obj: %u%%",
                      snap.ram_used_mb, snap.ram_total_mb, snap.tex_count, snap.obj_hit_pct);
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "MC3D Remix v%s (%s)  |  %s  |  %s",
                      app_ver, commit, vk_api, and_ver);
        std::snprintf(lines[line_count++], sizeof(lines[0]),
                      "%s, %s, %s", dev_name, cpu_name, gpu_name);
    }

    float max_tw = 0.0f;
    for (int i = 0; i < line_count; ++i) {
        max_tw = std::max(max_tw, MeasureTextWidth(line_h, lines[i]));
    }

    const float box_w = max_tw + pad_h * 2.0f;
    const float box_h = float(line_count) * line_h + float(line_count - 1) * line_gap + pad_v * 2.0f;

    // Exact NFSU2 DiagnosticOverlay style: top-right, 60% opacity dark pill, zero collision with top-right touch buttons!
    float right_x = w - 12.0f * s;
    const float top_y = 10.0f * s;
    if (touch_visible && !g_controls_hidden) {
        float sx0, sy0, sx1, sy1;
        ButtonRect(kIdxModeSwap, sx0, sy0, sx1, sy1);
        float ex0, ey0, ex1, ey1;
        ButtonRect(kIdxEditBtn, ex0, ey0, ex1, ey1);
        const float min_btn_left = std::min(sx0, ex0);
        if (min_btn_left > box_w + 20.0f * s) {
            right_x = min_btn_left - 10.0f * s;
        }
    }

    const float x0 = std::max(8.0f * s, right_x - box_w);
    const float x1 = x0 + box_w;
    const float y0 = top_y;
    const float y1 = y0 + box_h;

    EmitPanel(out, x0, y0, x1, y1,
              10.0f / 255.0f, 10.0f / 255.0f, 10.0f / 255.0f, 0.56f, 6.0f * s,
              std::max(1.0f, 1.0f * s),
              70.0f / 255.0f, 70.0f / 255.0f, 70.0f / 255.0f, 0.42f);

    const float text_rx = x1 - pad_h;
    float cy = y0 + pad_v + line_h * 0.5f;
    for (int i = 0; i < line_count; ++i) {
        const float a = (i == 0) ? 0.86f : (i == line_count - 1 ? 0.74f : 0.80f);
        const float r = (i == 0) ? 1.00f : (i == line_count - 1 ? 0.84f : 0.92f);
        const float g = (i == 0) ? 1.00f : (i == line_count - 1 ? 0.88f : 0.95f);
        const float b = (i == 0) ? 1.00f : (i == line_count - 1 ? 0.94f : 1.00f);
        EmitTextRight(out, text_rx, cy, line_h, r, g, b, a, lines[i]);
        cy += line_h + line_gap;
    }
}

void EmitQuickChatPicker(std::vector<Quad>& out, float w, float h, game::UiContext ctx) {
    if (!g_skin_ready.load(std::memory_order_relaxed)) return;
    if (!QuickChatUiEligible(ctx) || g_controls_hidden) {
        g_quick_chat_open = false;
        return;
    }
    if (!g_quick_chat_open) return;

    const float s = UiScale(w, h);
    const int count = online::QuickChatPresetCount();
    const float item_h = std::clamp(10.5f * s, 11.5f, h * 0.022f);
    const float vis = std::clamp(std::max(0.60f, g_opacity), 0.40f, 0.95f);
    const float border_w = std::max(1.25f, 1.45f * s);
    const float sh = std::max(1.0f, 1.1f * s);
    for (int i = 0; i < count; ++i) {
        float ix0, iy0, ix1, iy1;
        QuickChatItemRect(w, h, static_cast<size_t>(i), ix0, iy0, ix1, iy1);
        const char* label = online::QuickChatPresetText(i);
        // Outline-only + text (zero dark fill) for consistency with the Outline touchscreen skin
        EmitPanel(out, ix0, iy0, ix1, iy1,
                  0.0f, 0.0f, 0.0f, 0.0f, 8.0f * s,
                  border_w, 1.0f, 1.0f, 1.0f, vis * 0.88f);
        const float cx = (ix0 + ix1) * 0.5f;
        const float cy = (iy0 + iy1) * 0.5f;
        EmitTextCentered(out, cx + sh, cy + sh, item_h,
                         0.0f, 0.0f, 0.0f, vis * 0.65f, label);
        EmitTextCentered(out, cx, cy, item_h,
                         1.0f, 1.0f, 1.0f, std::min(1.0f, vis + 0.08f), label);
    }
}
// ============================================================================
void ReplaceAll(std::string& s, std::string_view from, std::string_view to) {
    if (from.empty()) return;
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

void AdaptRectangularSvg(SvgIcon icon, std::string& svg) {
    if (svg.find("viewBox=\"0 0 512 512\"") == std::string::npos) return;
    if (icon == SvgIcon::Gas) {
        ReplaceAll(svg, "viewBox=\"0 0 512 512\" width=\"512\" height=\"512\"",
                        "viewBox=\"0 0 512 1024\" width=\"512\" height=\"1024\"");
        ReplaceAll(svg, "width=\"512\" height=\"512\"", "width=\"512\" height=\"1024\"");
        ReplaceAll(svg, "x=\"28\" y=\"10\" width=\"72\" height=\"108\" rx=\"22\"",
                        "x=\"12\" y=\"12\" width=\"104\" height=\"232\" rx=\"26\"");
        ReplaceAll(svg, "<path ", "<path transform=\"translate(0 64)\" ");
        ReplaceAll(svg, "<rect x=\"42\" ", "<rect transform=\"translate(0 64)\" x=\"42\" ");
    } else if (icon == SvgIcon::Brake) {
        ReplaceAll(svg, "viewBox=\"0 0 512 512\" width=\"512\" height=\"512\"",
                        "viewBox=\"0 0 512 768\" width=\"512\" height=\"768\"");
        ReplaceAll(svg, "width=\"512\" height=\"512\"", "width=\"512\" height=\"768\"");
        ReplaceAll(svg, "x=\"12\" y=\"24\" width=\"104\" height=\"80\" rx=\"22\"",
                        "x=\"12\" y=\"12\" width=\"104\" height=\"168\" rx=\"24\"");
        ReplaceAll(svg, "<rect x=\"31\" ", "<rect transform=\"translate(0 32)\" x=\"31\" ");
    }
}

bool ReadSvgFile(const char* skin_dir, const char* icon_name, std::string& out) {
    const auto user_path = app::ExeDir() / "skins" / skin_dir / (std::string(icon_name) + ".svg");
    {
        std::ifstream f(user_path, std::ios::binary);
        if (f) {
            out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            if (!out.empty()) return true;
        }
    }
    const std::string asset_path = std::string("skins/mc3dr/") + skin_dir + "/" + icon_name + ".svg";
    size_t sz = 0;
    void* data = SDL_LoadFile(asset_path.c_str(), &sz);
    if (!data || sz == 0) {
        if (data) SDL_free(data);
        return false;
    }
    out.assign(static_cast<const char*>(data), sz);
    SDL_free(data);
    return true;
}

SvgIcon ActiveIconForButton(size_t i) {
    const Button& b = kButtons[i];
    if (!g_editing) {
        if (b.when == When::PlayNos && game::Telemetry().turbo_ready.load(std::memory_order_relaxed)) {
            return SvgIcon::Turbo;
        }
        if (b.when == When::PlaySpecial) {
            const int8_t st = game::Telemetry().special_type.load(std::memory_order_relaxed);
            if (st == 0) return SvgIcon::SpecialZone;
            if (st == 1) return SvgIcon::SpecialAgro;
            if (st == 2) return SvgIcon::SpecialRoar;
        }
    }
    return b.icon;
}

void StepGarageOrbitInertiaLocked(uint64_t now) {
    if (g_editing || !IsOrbitContext(CurrentUiContext())) {
        if (g_orbit_vel_yaw != 0.0f || g_orbit_vel_pitch != 0.0f) {
            g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
            game::ClearGarageTouchOrbit();
        }
        return;
    }
    const bool holding = std::any_of(g_fingers.begin(), g_fingers.end(), [](const Finger& f) {
        return f.role == Role::GarageOrbit || f.role == Role::GaragePinch;
    });
    if (holding) {
        g_orbit_last_ms = now;
        return;
    }
    if (std::fabs(g_orbit_vel_yaw) < 0.01f && std::fabs(g_orbit_vel_pitch) < 0.01f) {
        g_orbit_vel_yaw = g_orbit_vel_pitch = 0.0f;
        return;
    }
    const uint64_t dt_ms = (g_orbit_last_ms != 0 && now > g_orbit_last_ms) ? std::min<uint64_t>(now - g_orbit_last_ms, 50u) : 16u;
    g_orbit_last_ms = now;
    const float dt = float(dt_ms) * 0.001f;
    game::AddGarageTouchOrbit(g_orbit_vel_yaw * dt, g_orbit_vel_pitch * dt, 0.0f);
    const float decay = std::exp(-dt * 5.5f);
    g_orbit_vel_yaw *= decay;
    g_orbit_vel_pitch *= decay;
}

void UpdateFmvHoldLocked(uint64_t now) {
    const auto ctx = CurrentUiContext();
    if (ctx != game::UiContext::FmvSkippable || g_editing) {
        g_fmv_progress = 0.0f;
        g_fmv_last_ms = now;
        g_fmv_skip_fired = false;
        return;
    }
    const uint64_t dt_ms = (g_fmv_last_ms != 0 && now >= g_fmv_last_ms) ? std::min<uint64_t>(now - g_fmv_last_ms, 100u) : 16u;
    g_fmv_last_ms = now;

    bool holding = false;
    for (const Finger& f : g_fingers) {
        if (f.role == Role::FmvHold) {
            holding = true;
            break;
        }
    }
    if (holding) {
        g_fmv_progress = std::min(1.0f, g_fmv_progress + float(dt_ms) / kFmvHoldSkipMs);
        if (g_fmv_progress >= 1.0f && !g_fmv_skip_fired) {
            g_fmv_skip_fired = true;
            g_fmv_skip_pulse_until = now + kFmvSkipPulseMs;
            LOGI("[OK] touch: FMV hold-to-skip triggered");
        }
    } else {
        g_fmv_progress = std::max(0.0f, g_fmv_progress - float(dt_ms) / 220.0f);
    }
}

void UpdateMapHoldLocked(uint64_t now) {
    const auto ctx = CurrentUiContext();
    if (ctx != game::UiContext::Gameplay || g_editing) {
        g_map_hold_progress = 0.0f;
        g_map_hold_last_ms = now;
        g_map_hold_fired = false;
        g_map_was_down = false;
        return;
    }
    const uint64_t dt_ms = (g_map_hold_last_ms != 0 && now >= g_map_hold_last_ms)
                               ? std::min<uint64_t>(now - g_map_hold_last_ms, 100u)
                               : 16u;
    g_map_hold_last_ms = now;

    if (g_pressed[kIdxMap]) {
        g_map_was_down = true;
        g_map_hold_progress = std::min(1.0f, g_map_hold_progress + float(dt_ms) / kMapHoldFullMs);
        if (g_map_hold_progress >= 1.0f && !g_map_hold_fired) {
            g_map_hold_fired = true;
            g_map_full_pulse_until = now + kMapPulseMs;
            LOGI("[OK] touch: Map hold triggered Back button (Full Map)");
        }
    } else {
        if (g_map_was_down && !g_map_hold_fired) {
            g_map_tap_pulse_until = now + 100u;
        }
        g_map_was_down = false;
        g_map_hold_fired = false;
        g_map_hold_progress = std::max(0.0f, g_map_hold_progress - float(dt_ms) / 180.0f);
    }
}

void UpdateAutoGasBrakeCancelLocked(uint64_t now) {
    bool promoted = false;
    bool stick_promoted = false;
    float sx = 0.0f, sy = 0.0f;
    const auto ctx = CurrentUiContext();
    if (!g_editing && !g_controls_hidden && ctx == game::UiContext::Gameplay) {
        const bool countdown = game::Telemetry().race_countdown.load(std::memory_order_relaxed);
        for (Finger& f : g_fingers) {
            if (TryPromoteLoadingFingerLocked(f, now)) {
                promoted = true;
                if (f.role == Role::AnalogStick) {
                    stick_promoted = true;
                    sx = f.x;
                    sy = f.y;
                }
            }
            if (f.role == Role::Button && f.from_gas && f.gas_armed && !g_auto_gas &&
                (countdown || (f.gas_arm_ms != 0 && now >= f.gas_arm_ms + 140u))) {
                g_auto_gas = true;
            }
        }
        if (stick_promoted) UpdateAnalogStickLocked(sx, sy);
        if (promoted) Recount();
    }
    if (!g_auto_gas || g_editing || g_controls_hidden ||
        ctx != game::UiContext::Gameplay) {
        g_auto_gas_brake_start_ms = 0;
        return;
    }
    if (g_pressed[kIdxBrake]) {
        if (g_auto_gas_brake_start_ms == 0) {
            g_auto_gas_brake_start_ms = now;
        } else if (now - g_auto_gas_brake_start_ms >= kAutoGasBrakeCancelMs) {
            ClearAutoGasLocked();
        }
    } else {
        g_auto_gas_brake_start_ms = 0;
    }
}

void UpdateTutorialLocked(uint64_t now) {
    const uint64_t dt_ms = (g_tut_last_ms != 0 && now >= g_tut_last_ms)
                               ? std::min<uint64_t>(now - g_tut_last_ms, 100u)
                               : 16u;
    g_tut_last_ms = now;

    const auto ctx = CurrentUiContext();
    const auto& tel = game::Telemetry();
    const bool touch_vis = !g_editing && !g_controls_hidden && input::g_touch.load(std::memory_order_relaxed) &&
                           (CurrentFadeAlphaLocked(now) > 0.5f);
    const bool touch_ok = touch_vis && (ctx == game::UiContext::Gameplay);
    const uint32_t seen = game::Opt().tutorial_seen;

    if (g_tut_active != TutKind::None) {
        bool cond_ok = false;
        switch (g_tut_active) {
            case TutKind::Turbo:   cond_ok = tel.turbo_ready.load(std::memory_order_relaxed); break;
            case TutKind::Special: cond_ok = tel.special_ready.load(std::memory_order_relaxed); break;
            case TutKind::Flash:   cond_ok = tel.flash_challenge_ready.load(std::memory_order_relaxed); break;
            case TutKind::Launch:  cond_ok = tel.race_countdown.load(std::memory_order_relaxed); break;
            default:               cond_ok = false; break;
        }
        if (!touch_ok || !cond_ok) {
            g_tut_active = TutKind::None;
        }
    } else if (touch_ok && g_tut_dim < 0.05f && now >= g_tut_cooldown_until) {
        const size_t launch_idx = game::Opt().auto_burnout ? kIdxGas : kIdxBurnout;
        if (!(seen & kTutBitLaunch) && !g_layout[launch_idx].hidden &&
            tel.race_countdown.load(std::memory_order_relaxed)) {
            g_tut_active = TutKind::Launch;
            g_tut_visual = TutKind::Launch;
            g_tut_started_ms = now;
            LOGI("[OK] touch: starting first-time Pre-Race Burnout Launch hint");
        } else if (!(seen & kTutBitFlash) && !g_layout[kIdxFlash].hidden &&
                   tel.flash_challenge_ready.load(std::memory_order_relaxed)) {
            g_tut_active = TutKind::Flash;
            g_tut_visual = TutKind::Flash;
            g_tut_started_ms = now;
            LOGI("[OK] touch: starting first-time Flash High Beams rival challenge slow-mo spotlight");
        } else if (!(seen & kTutBitTurbo) && !g_layout[kIdxNitro].hidden &&
                   tel.turbo_ready.load(std::memory_order_relaxed)) {
            g_tut_active = TutKind::Turbo;
            g_tut_visual = TutKind::Turbo;
            g_tut_started_ms = now;
            LOGI("[OK] touch: starting first-time Slipstream Turbo slow-mo spotlight");
        } else if (!(seen & kTutBitSpecial) && !g_layout[kIdxSpecial].hidden &&
                   tel.special_full.load(std::memory_order_relaxed)) {
            g_tut_active = TutKind::Special;
            g_tut_visual = TutKind::Special;
            g_tut_started_ms = now;
            LOGI("[OK] touch: starting first-time Special Ability slow-mo spotlight");
        }
    }

    if (g_tut_active != TutKind::None) {
        g_tut_dim = std::min(1.0f, g_tut_dim + float(dt_ms) / 220.0f);
    } else {
        g_tut_dim = std::max(0.0f, g_tut_dim - float(dt_ms) / 240.0f);
        if (g_tut_dim <= 0.001f) {
            g_tut_visual = TutKind::None;
        }
    }

    // Non-blocking Garage Drag/Pinch hint fade
    const bool show_garage_hint = touch_vis && (ctx == game::UiContext::Garage) && !(seen & kTutBitGarage);
    if (show_garage_hint) {
        g_garage_hint_alpha = std::min(1.0f, g_garage_hint_alpha + float(dt_ms) / 320.0f);
    } else {
        g_garage_hint_alpha = std::max(0.0f, g_garage_hint_alpha - float(dt_ms) / 220.0f);
    }

    // Non-blocking Full City Map < > Switch City hint fade (auto-dismisses after 5.5s or on tap)
    const bool in_city_map = (ctx == game::UiContext::MainMenu) &&
                             tel.in_city_map.load(std::memory_order_relaxed) &&
                             !g_layout[kIdxCityLeft].hidden && !g_layout[kIdxCityRight].hidden;
    if (touch_vis && in_city_map && !(seen & kTutBitCityMap)) {
        if (g_city_hint_start_ms == 0) g_city_hint_start_ms = now;
        if (now > g_city_hint_start_ms + 5500u) {
            game::Opt().tutorial_seen |= kTutBitCityMap;
            g_tut_save_pending.store(true, std::memory_order_relaxed);
            g_city_hint_alpha = std::max(0.0f, g_city_hint_alpha - float(dt_ms) / 240.0f);
        } else {
            g_city_hint_alpha = std::min(1.0f, g_city_hint_alpha + float(dt_ms) / 260.0f);
        }
    } else {
        if (!in_city_map) g_city_hint_start_ms = 0;
        g_city_hint_alpha = std::max(0.0f, g_city_hint_alpha - float(dt_ms) / 220.0f);
    }

    // Non-blocking first-time Bike Lean Steering hint (~100 km/h) when Auto Weight Transfer is OFF
    const bool is_bike = tel.is_bike.load(std::memory_order_relaxed);
    const bool bike_ok = touch_ok && !game::Opt().auto_weight_transfer && is_bike &&
                         !(seen & kTutBitBikeSteer) && !g_layout[kIdxWeightTransfer].hidden;
    const float speed_kmh = tel.speed_kmh.load(std::memory_order_relaxed);
    if (bike_ok) {
        if (g_bike_hint_start_ms == 0 && speed_kmh >= 95.0f) {
            g_bike_hint_start_ms = now;
            g_bike_hint_combo_ms = 0;
            LOGI("[OK] touch: starting first-time Bike Lean Steering hint (%.0f km/h)", double(speed_kmh));
        } else if (g_bike_hint_start_ms != 0 && speed_kmh < 25.0f && g_bike_hint_combo_ms == 0) {
            g_bike_hint_start_ms = 0;
        }
        if (g_bike_hint_start_ms != 0) {
            const bool steering_now = EffectiveAnalogMode()
                                          ? (std::fabs(g_stick_raw_x) >= 0.15f)
                                          : (g_pressed[kIdxSteerLeft] || g_pressed[kIdxSteerRight]);
            if (g_pressed[kIdxWeightTransfer] && steering_now) {
                g_bike_hint_combo_ms += dt_ms;
            }
            if (g_bike_hint_combo_ms >= 350u || now > g_bike_hint_start_ms + 9000u) {
                game::Opt().tutorial_seen |= kTutBitBikeSteer;
                g_tut_save_pending.store(true, std::memory_order_relaxed);
                g_bike_hint_alpha = std::max(0.0f, g_bike_hint_alpha - float(dt_ms) / 240.0f);
            } else {
                g_bike_hint_alpha = std::min(1.0f, g_bike_hint_alpha + float(dt_ms) / 260.0f);
            }
        } else {
            g_bike_hint_alpha = std::max(0.0f, g_bike_hint_alpha - float(dt_ms) / 220.0f);
        }
    } else {
        if (!is_bike || game::Opt().auto_weight_transfer || (seen & kTutBitBikeSteer)) {
            g_bike_hint_start_ms = 0;
            g_bike_hint_combo_ms = 0;
        }
        g_bike_hint_alpha = std::max(0.0f, g_bike_hint_alpha - float(dt_ms) / 220.0f);
    }

    const float e = g_tut_dim * g_tut_dim * (3.0f - 2.0f * g_tut_dim);
    const bool slow_mo = (ctx == game::UiContext::Gameplay && !g_editing && TutUsesSlowMo(g_tut_visual));
    const float target_scale = slow_mo ? (1.0f - 0.90f * e) : 1.0f;
    game::Telemetry().tutorial_time_scale.store(std::clamp(target_scale, 0.10f, 1.0f), std::memory_order_relaxed);
}

}  // namespace

bool OnEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            KeyEvent(e.key);
            return true;
        case SDL_EVENT_TEXT_INPUT:
            for (const char* c = e.text.text; c && *c; c++)
                if (uint8_t(*c) < 0x80 && *c >= ' ') input::OnChar(unsigned(*c));
            return true;
        case SDL_EVENT_MOUSE_MOTION:
            if (e.motion.which == SDL_TOUCH_MOUSEID) return true;
            input::g_keyboard = true;
            input::g_touch = false;
            if (input::Active() && input::Play()) AddLook(e.motion.xrel, e.motion.yrel);
            return true;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.which == SDL_TOUCH_MOUSEID) return true;
            if (int vk = input::VkOfButton(e.button.button)) input::g_down[size_t(vk)] = e.button.down;
            input::g_keyboard = true;
            input::g_touch = false;
            return true;
        case SDL_EVENT_MOUSE_WHEEL:
            if (e.wheel.y != 0) {
                int notch = e.wheel.y > 0 ? 1 : -1;
                input::g_wheel_ms[notch < 0] = NowMs();
                if (input::Active() && !input::Play() && !input::KeyCaptureUp()) input::g_wheel += notch;
            }
            return true;
        case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_FINGER_MOTION:
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            float x = e.tfinger.x * Width(), y = e.tfinger.y * Height();
            bool handled = true;
            AdvAction deferred_adv = AdvAction::None;
            {
                std::lock_guard lock(g_lock);
                EnsureLayout();
                if (e.type == SDL_EVENT_FINGER_DOWN) {
                    FingerDown(e.tfinger.fingerID, x, y);
                } else {
                    bool ours = std::any_of(g_fingers.begin(), g_fingers.end(),
                                            [&](const Finger& f) { return f.id == e.tfinger.fingerID; });
                    if (!ours) {
                        handled = false;
                    } else if (e.type == SDL_EVENT_FINGER_MOTION) {
                        FingerMove(e.tfinger.fingerID, x, y);
                    } else {
                        FingerUp(e.tfinger.fingerID);
                    }
                }
                deferred_adv = g_adv_deferred_action;
                g_adv_deferred_action = AdvAction::None;
            }
            if (deferred_adv != AdvAction::None) {
                ExecuteAdvancedAction(deferred_adv);
            }
            if (g_tut_save_pending.exchange(false, std::memory_order_relaxed)) {
                app::Save();
            }
            return handled;
        }
        default:
            return false;
    }
}

// Translate MC3D's live remapped (dev, key) binding directly into Xbox pad state (verified from x86_recomp.7.cpp)
void ApplyFallbackPress(input::Pad& pad, int p) {
    if (p == kSteerLeft) {
        pad.lx = int16_t(-32767);
    } else if (p == kSteerRight) {
        pad.lx = int16_t(32767);
    } else if (p >= 0 && p < kBit) {
        pad.analog[p] = 0xFF;
    } else if (p >= kBit) {
        pad.buttons |= uint16_t(1u << (p - kBit));
    }
}

void ApplyRemappedAction(input::Pad& pad, game::GameAction act, int dir_sign, int fallback_press) {
    if (act >= game::GameAction::Count) {
        ApplyFallbackPress(pad, fallback_press);
        return;
    }
    const auto& slot = game::Telemetry().bindings[static_cast<size_t>(act)];
    const uint32_t dev = slot.dev.load(std::memory_order_relaxed);
    const uint32_t key = slot.key.load(std::memory_order_relaxed);

    if (act == game::GameAction::SteerAxis) {
        if (dir_sign == 0) return;
        const int16_t val = (dir_sign < 0) ? int16_t(-32767) : int16_t(32767);
        if (dev == 0x09u) {
            if (key == 0x0000u) { pad.lx = val; return; }            // Left Analog X
            if (key == 0x0002u) { pad.rx = val; return; }            // Right Analog X
            if (key == 0x000Cu) {                                    // D-Pad Left / Right
                pad.buttons |= uint16_t(dir_sign < 0 ? (1u << 2) : (1u << 3));
                return;
            }
        }
        pad.lx = val;
        return;
    }

    if (dev == 0x06u && key != 0u) {
        // MC3D internal gamepad button bitmask -> exact Xbox XINPUT_GAMEPAD mapping
        if (key & 0x0001u) pad.analog[kAnalogWhite] = 0xFF;  // L2 -> White
        if (key & 0x0002u) pad.analog[kAnalogBlack] = 0xFF;  // R2 -> Black
        if (key & 0x0004u) pad.analog[kAnalogLT] = 0xFF;     // L1 -> LT
        if (key & 0x0008u) pad.analog[kAnalogRT] = 0xFF;     // R1 -> RT
        if (key & 0x0010u) pad.analog[kAnalogY] = 0xFF;      // Triangle -> Y
        if (key & 0x0020u) pad.analog[kAnalogB] = 0xFF;      // Circle -> B
        if (key & 0x0040u) pad.analog[kAnalogA] = 0xFF;      // XButton -> A
        if (key & 0x0080u) pad.analog[kAnalogX] = 0xFF;      // Square -> X
        if (key & 0x0100u) pad.buttons |= uint16_t(1u << 5); // Select -> Back
        if (key & 0x0200u) pad.buttons |= uint16_t(1u << 6); // L3
        if (key & 0x0400u) pad.buttons |= uint16_t(1u << 7); // R3
        if (key & 0x0800u) pad.buttons |= uint16_t(1u << 4); // Start
        if (key & 0x1000u) pad.buttons |= uint16_t(1u << 0); // D-Pad Up
        if (key & 0x2000u) pad.buttons |= uint16_t(1u << 3); // D-Pad Right
        if (key & 0x4000u) pad.buttons |= uint16_t(1u << 1); // D-Pad Down
        if (key & 0x8000u) pad.buttons |= uint16_t(1u << 2); // D-Pad Left
        return;
    }
    if (dev == 0x08u) {
        if (key == 0x0008u) { pad.analog[kAnalogLT] = 0xFF; return; }
        if (key == 0x0009u) { pad.analog[kAnalogRT] = 0xFF; return; }
    }
    if (dev == 0x09u) {
        switch (key) {
            case 0x0004u: pad.ly = int16_t(32767); return;   // L Analog Up
            case 0x0005u: pad.ly = int16_t(-32767); return;  // L Analog Down
            case 0x0006u: pad.lx = int16_t(-32767); return;  // L Analog Left
            case 0x0007u: pad.lx = int16_t(32767); return;   // L Analog Right
            case 0x0008u: pad.ry = int16_t(32767); return;   // R Analog Up
            case 0x0009u: pad.ry = int16_t(-32767); return;  // R Analog Down
            case 0x000Au: pad.rx = int16_t(-32767); return;  // R Analog Left
            case 0x000Bu: pad.rx = int16_t(32767); return;   // R Analog Right
            default: break;
        }
    }
    ApplyFallbackPress(pad, fallback_press);
}

void ApplyRemappedSteer(input::Pad& pad, float steer_f) {
    if (std::fabs(steer_f) < 0.02f) return;
    const float clamped = std::clamp(steer_f, -1.0f, 1.0f);
    const int16_t val = int16_t(std::lround(clamped * 32767.0f));
    const auto& slot = game::Telemetry().bindings[static_cast<size_t>(game::GameAction::SteerAxis)];
    const uint32_t dev = slot.dev.load(std::memory_order_relaxed);
    const uint32_t key = slot.key.load(std::memory_order_relaxed);
    if (dev == 0x09u) {
        if (key == 0x0000u) { pad.lx = val; return; }            // Left Analog X
        if (key == 0x0002u) { pad.rx = val; return; }            // Right Analog X
        if (key == 0x000Cu) {                                    // D-Pad Left / Right
            if (std::fabs(clamped) >= 0.18f) {
                pad.buttons |= uint16_t(clamped < 0.0f ? (1u << 2) : (1u << 3));
            }
            return;
        }
    }
    pad.lx = val;
}

void Apply(int port, input::Pad& pad) {
    if (port != 0) return;
    if (g_advanced_open.load(std::memory_order_relaxed)) {
        AdvAction pad_act = AdvAction::None;
        {
            std::lock_guard lock(g_lock);
            const uint64_t now = NowMs();
            const bool a_now = pad.analog[0] > 0x40;
            const bool b_now = pad.analog[1] > 0x40;
            const bool up_now = ((pad.buttons & (1u << 0)) != 0u) || (pad.ly > 18000);
            const bool dn_now = ((pad.buttons & (1u << 1)) != 0u) || (pad.ly < -18000);
            const bool lf_now = (pad.buttons & (1u << 2)) != 0u;
            const bool rt_now = (pad.buttons & (1u << 3)) != 0u;

            const bool grace_ok = (now >= g_adv_opened_ms + 220u);
            const bool up_edge = up_now && !((g_adv_prev_pad_buttons & (1u << 0)) != 0u || g_adv_prev_stick_up);
            const bool dn_edge = dn_now && !((g_adv_prev_pad_buttons & (1u << 1)) != 0u || g_adv_prev_stick_down);
            const bool lf_edge = lf_now && ((g_adv_prev_pad_buttons & (1u << 2)) == 0u);
            const bool rt_edge = rt_now && ((g_adv_prev_pad_buttons & (1u << 3)) == 0u);
            const bool a_edge = a_now && !g_adv_prev_pad_a;
            const bool b_edge = b_now && !g_adv_prev_pad_b;

            if (grace_ok) {
                if (g_adv_tab == 0) {
                    if (up_edge) {
                        if (g_adv_focus == 0 || g_adv_focus == 1) g_adv_focus = 5;
                        else if (g_adv_focus == 2 || g_adv_focus == 3) g_adv_focus = 0;
                        else if (g_adv_focus == 4) g_adv_focus = 2;
                        else g_adv_focus = 4;
                    }
                    if (dn_edge) {
                        if (g_adv_focus == 0 || g_adv_focus == 1) g_adv_focus = 2;
                        else if (g_adv_focus == 2 || g_adv_focus == 3) g_adv_focus = 4;
                        else if (g_adv_focus == 4) g_adv_focus = 5;
                        else g_adv_focus = 0;
                    }
                    if ((g_adv_focus == 0 || g_adv_focus == 1) && (lf_edge || rt_edge)) {
                        g_adv_focus = (g_adv_focus == 0) ? 1 : 0;
                    } else if ((g_adv_focus == 2 || g_adv_focus == 3) && (lf_edge || rt_edge)) {
                        g_adv_focus = (g_adv_focus == 2) ? 3 : 2;
                    } else if (a_edge) {
                        const vkdrv::DriverRuntimeStatus st = vkdrv::GetStatus();
                        pad_act = ResolveAdvancedButtonAction(g_adv_focus, st);
                    }
                } else {
                    if (lf_edge || rt_edge || up_edge || dn_edge) {
                        g_adv_tab = 0;
                    } else if (a_edge) {
                        pad_act = AdvAction::Close;
                    }
                }
                if (b_edge) {
                    pad_act = AdvAction::Close;
                }
            }

            g_adv_prev_pad_buttons = pad.buttons;
            g_adv_prev_pad_a = a_now;
            g_adv_prev_pad_b = b_now;
            g_adv_prev_stick_up = (pad.ly > 18000);
            g_adv_prev_stick_down = (pad.ly < -18000);
        }
        // Suppress all controller inputs to MC3's Main Menu while Advanced Options overlay is open
        pad.buttons = 0;
        std::memset(pad.analog, 0, sizeof(pad.analog));
        pad.lx = pad.ly = pad.rx = pad.ry = 0;
        if (pad_act != AdvAction::None) {
            ExecuteAdvancedAction(pad_act);
        }
        return;
    }
    if (g_editing) return;
    std::lock_guard lock(g_lock);
    const uint64_t now = NowMs();
    UpdateFmvHoldLocked(now);
    Recount();
    UpdateMapHoldLocked(now);
    UpdateAutoGasBrakeCancelLocked(now);
    UpdateTutorialLocked(now);
    bool used = false;
    bool gas_held = false;
    int steer = 0;
    const auto ctx = CurrentUiContext();
    const bool in_city_map_now =
        (ctx == game::UiContext::MainMenu) &&
        game::Telemetry().in_city_map.load(std::memory_order_relaxed);
    static bool s_was_city_map = false;
    static uint64_t s_city_map_enter_ms = 0;
    if (in_city_map_now && !s_was_city_map) {
        s_city_map_enter_ms = now;
        g_map_tap_pulse_until = 0;
        g_map_full_pulse_until = 0;
    }
    s_was_city_map = in_city_map_now;
    const bool city_btns_locked = !in_city_map_now || (now < s_city_map_enter_ms + 220u);

    if (ctx != game::UiContext::Gameplay || g_controls_hidden) {
        ClearAutoGasLocked();
    }
    const bool analog = EffectiveAnalogMode();
    const bool is_bike = (ctx == game::UiContext::Gameplay) &&
                         game::Telemetry().is_bike.load(std::memory_order_relaxed);

    for (size_t i = 0; i < kButtonCount; i++) {
        if (!g_pressed[i]) continue;
        const int p = kButtons[i].press;
        if (p == kModeSwap || p == kEditBtn || p == kSteerStick || p == kQuickChat) continue;
        if ((i == kIdxCityLeft || i == kIdxCityRight) && city_btns_locked) continue;
        used = true;
        if (i == kIdxMap) continue;  // Handled by tap (mini-map) vs hold (Xbox Back -> full map)
        if (kButtons[i].action == game::GameAction::Gas) gas_held = true;
        if (p == kSteerLeft) {
            steer -= 1;
        } else if (p == kSteerRight) {
            steer += 1;
        } else if (p == kBurnout) {
            // Burnout: simultaneously hold Gas + Handbrake (synced with any in-game remaps!)
            ApplyRemappedAction(pad, game::GameAction::Gas, 0, kAnalogRT);
            ApplyRemappedAction(pad, game::GameAction::Handbrake, 0, kAnalogA);
        } else {
            ApplyRemappedAction(pad, kButtons[i].action, 0, p);
        }
    }

    if (ctx == game::UiContext::Gameplay && g_auto_gas && !g_pressed[kIdxGas] && !g_pressed[kIdxBrake]) {
        ApplyRemappedAction(pad, game::GameAction::Gas, 0, kAnalogRT);
        gas_held = true;
        used = true;
    }

    // Map button: short tap toggles mini-map (GameAction::Map); hold opens Full City Map via Xbox Back (1 << 5)
    if (ctx == game::UiContext::Gameplay) {
        if (now < g_map_tap_pulse_until) {
            ApplyRemappedAction(pad, game::GameAction::Map, 0, kBit + 5);
            used = true;
        }
        if (now < g_map_full_pulse_until) {
            pad.buttons |= uint16_t(1u << 5);  // Xbox Back / Select -> Full City Map
            used = true;
        }
    }

    // QoL: Pressing/holding Gas during pre-race cinematic camera preview also presses B to skip
    // straight into the 3-2-1 countdown (where Auto Burnout seamlessly takes over).
    static uint64_t g_intro_gas_start_ms = 0;
    const bool in_race_intro = (ctx == game::UiContext::Gameplay) &&
                               game::Telemetry().race_intro.load(std::memory_order_relaxed);
    if (in_race_intro && gas_held) {
        if (g_intro_gas_start_ms == 0) g_intro_gas_start_ms = now;
        // Pulse B every 120ms starting immediately (ON on frame 0) so both edge- and level-triggered
        // skip checks fire cleanly even if Gas was held before the preview became skippable.
        if ((((now - g_intro_gas_start_ms) / 120u) & 1u) == 0u) {
            pad.analog[kAnalogB] = 0xFF;
        }
    } else {
        g_intro_gas_start_ms = 0;
    }

    // QoL: Auto Burnout — when holding Gas during pre-race 3-2-1 countdown, automatically hold Handbrake
    // for a perfect burnout boost launch, releasing Handbrake the instant GO! fires.
    if (ctx == game::UiContext::Gameplay && gas_held && game::Opt().auto_burnout &&
        game::Telemetry().race_countdown.load(std::memory_order_relaxed)) {
        ApplyRemappedAction(pad, game::GameAction::Handbrake, 0, kAnalogA);
    }

    // Steering in Gameplay, OR full 2D Left-Stick navigation in Menus & Garage when Analog Stick is active!
    float steer_f = 0.0f;
    if (IsMenuLike(ctx)) {
        if (analog) {
            if (std::fabs(g_stick_x) >= 0.12f) {
                pad.lx = int16_t(std::lround(std::clamp(g_stick_x, -1.0f, 1.0f) * 32767.0f));
                used = true;
            }
            if (std::fabs(g_stick_y) >= 0.12f) {
                pad.ly = int16_t(std::lround(std::clamp(-g_stick_y, -1.0f, 1.0f) * 32767.0f));
                used = true;
            }
        }
    } else {
        steer_f = (steer != 0) ? float(steer) : (analog ? g_stick_x : 0.0f);
        if (std::fabs(steer_f) >= 0.02f) {
            ApplyRemappedSteer(pad, steer_f);
            used = true;
        }
        if (analog && ctx == game::UiContext::Gameplay && std::fabs(g_stick_y) >= 0.06f) {
            // Thumbstick up/down smoothly controls bike tuck forward / wheelie back!
            pad.ly = int16_t(std::lround(std::clamp(-g_stick_y, -1.0f, 1.0f) * 32767.0f));
            used = true;
        }
    }

    // Motorcycles auto-combine Weight Transfer when turning/wheelie/tucking if Auto Weight Transfer is ON.
    if (is_bike && game::Opt().auto_weight_transfer &&
        (steer != 0 || std::fabs(steer_f) >= 0.03f || (analog && std::fabs(g_stick_y) >= 0.08f))) {
        ApplyRemappedAction(pad, game::GameAction::WeightTransfer, 0, kAnalogB);
    }

    // Native direct-touch Garage car orbit fling inertia (directly drives polar camera angles, never pad.rx/ry!)
    StepGarageOrbitInertiaLocked(now);

    // Swipe gestures: during Gameplay, Radio Left/Right follow remapped MUSIC_DOWN / MUSIC_UP!
    for (int bit = 0; bit < 4; ++bit) {
        if (now < g_pulse_until[bit]) {
            used = true;
            if (ctx == game::UiContext::Gameplay && bit == 2) {
                ApplyRemappedAction(pad, game::GameAction::RadioPrev, 0, kBit + 2);
            } else if (ctx == game::UiContext::Gameplay && bit == 3) {
                ApplyRemappedAction(pad, game::GameAction::RadioNext, 0, kBit + 3);
            } else {
                pad.buttons |= uint16_t(1u << bit);
            }
        }
    }

    // First-time spotlight tap completion -> fire Turbo, Special, or Flash cleanly as time ramps back to 100%
    if (ctx == game::UiContext::Gameplay && now < g_tut_fire_pulse_until) {
        if (g_tut_fire_kind == TutKind::Turbo) {
            ApplyRemappedAction(pad, game::GameAction::Nitro, 0, kAnalogX);
            used = true;
        } else if (g_tut_fire_kind == TutKind::Special) {
            ApplyRemappedAction(pad, game::GameAction::Special, 0, kBit + 6);
            used = true;
        } else if (g_tut_fire_kind == TutKind::Flash) {
            ApplyRemappedAction(pad, game::GameAction::FlashLights, 0, kAnalogWhite);
            used = true;
        }
    }

    // FMV hold-anywhere skip completed -> fire Start + A to skip movie cleanly
    if (now < g_fmv_skip_pulse_until) {
        pad.buttons |= uint16_t(1u << 4);  // Start
        pad.analog[kAnalogA] = 0xFF;       // A
        used = true;
    }

    if (now < g_back_until) {
        used = true;
        if (IsMenuLike(ctx)) pad.analog[kAnalogB] = 0xFF;
        else ApplyRemappedAction(pad, game::GameAction::Pause, 0, kBit + 4);
    }

    if (used) pad.connected = true;
}

bool Shown() {
    std::lock_guard lock(g_lock);
    return CurrentFadeAlphaLocked(NowMs()) > 0.005f;
}

void BuildOverlay(std::vector<Quad>& out, float screen_w, float screen_h) {
    if (screen_w > 1.0f && screen_h > 1.0f) {
        host::SetWindowPixels(int(std::lround(screen_w)), int(std::lround(screen_h)));
    }
    const float w_pre = (screen_w > 1.0f) ? screen_w : Width();
    const float h_pre = (screen_h > 1.0f) ? screen_h : Height();

    // Collect online player arrows OUTSIDE g_lock so the Vulkan render thread never blocks Android touch
    // input (SDL_EVENT_FINGER_MOTION) or the game thread's ReadPad() while acquiring online_client's mutex!
    static thread_local std::vector<online::RemoteArrow> s_arrows;
    s_arrows.clear();
    {
        const auto ui_ctx = static_cast<game::UiContext>(game::Telemetry().ui_context.load(std::memory_order_relaxed));
        const bool in_city_map = game::Telemetry().in_city_map.load(std::memory_order_relaxed);
        const bool in_game_pause = game::Telemetry().in_game_pause.load(std::memory_order_relaxed);
        const bool in_save_screen = game::Telemetry().in_save_screen.load(std::memory_order_relaxed);
        if (g_skin_ready.load(std::memory_order_relaxed) && g_online_player_arrow_uv.valid &&
            game::Opt().online_mode &&
            (ui_ctx == game::UiContext::Gameplay || in_game_pause) &&
            !in_city_map && !in_save_screen) {
            online::CollectRemoteArrows(w_pre, h_pre, s_arrows);
        }
    }

    std::lock_guard lock(g_lock);
    EnsureLayout();
    const uint64_t now = NowMs();
    UpdateFmvHoldLocked(now);
    UpdateMapHoldLocked(now);
    UpdateAutoGasBrakeCancelLocked(now);
    UpdateTutorialLocked(now);

    const bool editing = g_editing;
    const bool adv_open = g_advanced_open.load(std::memory_order_relaxed);
    const float fade_alpha = CurrentFadeAlphaLocked(now);
    const float w = w_pre;
    const float h = h_pre;

    if (adv_open) {
        EmitAdvancedOptionsOverlay(out, w, h, now);
        if (out.size() > 1u) {
            std::stable_partition(out.begin(), out.end(), [](const Quad& q) { return q.mode != 0u; });
        }
        return;
    }

    // Always render Display Logs (Off / Minimal / Full) and Online Player yellow arrows even when touch controls are faded out
    if (!editing) {
        if (!s_arrows.empty()) {
            const bool show_names = game::Opt().online_show_names;
            const uint32_t name_step = std::clamp<uint32_t>(game::Opt().online_name_size, 1u, 10u);
            // Step 1 = 8px, +4px per step (2=12px, 3=16px, ..., 10=44px)
            const float name_px = (4.0f + float(name_step) * 4.0f) * std::clamp(h / 1080.0f, 0.75f, 1.35f);
            for (const auto& ar : s_arrows) {
                const float half_w = ar.size_px * 0.55f;
                const float height = ar.size_px;
                const float x0 = ar.screen_x - half_w;
                const float y0 = ar.screen_y - height;
                const float x1 = ar.screen_x + half_w;
                const float y1 = ar.screen_y;
                out.push_back(Quad{
                    x0, y0, x1, y1,
                    g_online_player_arrow_uv.u0, g_online_player_arrow_uv.v0,
                    g_online_player_arrow_uv.u1, g_online_player_arrow_uv.v1,
                    1.0f, 1.0f, 1.0f, 0.96f,
                    0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                    0u,
                });
                if (show_names && !ar.nickname.empty()) {
                    const float name_h = name_px;
                    const float name_cy = y0 - name_h * 0.70f - 2.0f;
                    const float sh = std::max(1.0f, name_h * 0.09f);
                    EmitTextCentered(out, ar.screen_x + sh, name_cy + sh, name_h,
                                     0.0f, 0.0f, 0.0f, 0.85f, ar.nickname.c_str());
                    EmitTextCentered(out, ar.screen_x, name_cy, name_h,
                                     1.0f, 0.97f, 0.80f, 0.98f, ar.nickname.c_str());
                }
            }
        }
        EmitVerifyFilesOverlay(out, w, h, now);
        EmitDisplayLogsOverlay(out, w, h, fade_alpha > 0.05f);
        EmitQuickChatPicker(out, w, h, CurrentUiContext());
    }

    if (!editing && fade_alpha <= 0.004f) {
        // Batch all SDF backgrounds before Tex glyphs/arrows into at most 2 Vulkan draw calls.
        if (out.size() > 1u) {
            std::stable_partition(out.begin(), out.end(), [](const Quad& q) { return q.mode != 0u; });
        }
        return;
    }

    const float th = std::max(2.0f, h / 360.0f);
    const uint32_t skin = std::min<uint32_t>(g_skin, kSkins - 1);
    const bool atlas_ok = g_skin_ready.load(std::memory_order_relaxed);

    // 1. Editor backdrop + 5% snap grid + live magnetic symmetry alignment guides (zero ImGui!)
    if (editing) {
        EmitPanel(out, 0, 0, w, h, 0.03f, 0.04f, 0.06f, 0.56f, 0.0f);
        if (g_snap_grid) {
            for (int step = 1; step < 20; ++step) {
                const float f = float(step) * 0.05f;
                const bool major = (step == 5 || step == 10 || step == 15);
                const float a = major ? 0.13f : 0.045f;
                EmitPanel(out, w * f - 0.5f, 0, w * f + 0.5f, h, 1.0f, 1.0f, 1.0f, a, 0.0f);
                EmitPanel(out, 0, h * f - 0.5f, w, h * f + 0.5f, 1.0f, 1.0f, 1.0f, a, 0.0f);
            }
        } else {
            for (float f : {0.25f, 0.50f, 0.75f}) {
                EmitPanel(out, w * f - 0.5f, 0, w * f + 0.5f, h, 1.0f, 1.0f, 1.0f, 0.09f, 0.0f);
                EmitPanel(out, 0, h * f - 0.5f, w, h * f + 0.5f, 1.0f, 1.0f, 1.0f, 0.09f, 0.0f);
            }
        }
        // Live glowing alignment guides when magnetically snapped during drag
        if (g_guide_x >= 0.0f) {
            EmitPanel(out, w * g_guide_x - 1.0f, 0, w * g_guide_x + 1.0f, h, 0.25f, 0.92f, 1.0f, 0.75f, 0.0f);
        }
        if (g_guide_mirror_x >= 0.0f) {
            EmitPanel(out, w * g_guide_mirror_x - 1.0f, 0, w * g_guide_mirror_x + 1.0f, h, 1.0f, 0.80f, 0.28f, 0.55f, 0.0f);
        }
        if (g_guide_y >= 0.0f) {
            EmitPanel(out, 0, h * g_guide_y - 1.0f, w, h * g_guide_y + 1.0f, 0.25f, 0.92f, 1.0f, 0.75f, 0.0f);
        }
    }

    // 2. FMV Skippable Cinema Mode: minimal bottom-center circular progress animation + 75% transparent "Hold to Skip" text (no icon, no border)
    const auto ctx = CurrentUiContext();
    if (!editing && ctx == game::UiContext::FmvSkippable) {
        const float prog = g_fmv_progress;
        const float base_a = fade_alpha * (prog > 0.01f ? 0.90f : 0.75f);

        const char* label = "Hold to Skip";
        const float text_h = std::clamp(h * 0.032f, 18.0f, 40.0f);
        const float ring_r = text_h * 0.56f;
        const float ring_th = std::max(2.6f, ring_r * 0.24f);
        const float gap = text_h * 0.48f;
        const float text_w = MeasureTextWidth(text_h, label);
        const float total_w = ring_r * 2.0f + gap + text_w;
        const float group_x0 = (w - total_w) * 0.5f;
        const float cy = h * 0.88f;
        const float ring_cx = group_x0 + ring_r;
        const float text_cx = group_x0 + ring_r * 2.0f + gap + text_w * 0.5f;

        // Simple circular progress ring (subtle track + smooth clockwise white fill when holding)
        const float track_a = (prog > 0.01f ? 0.34f : 0.28f) * base_a;
        const float active_a = 0.95f * fade_alpha;
        EmitRing(out, ring_cx, cy, ring_r, ring_th, prog,
                 1.0f, 1.0f, 1.0f, active_a,
                 1.0f, 1.0f, 1.0f, track_a);

        // Clean centered "Hold to Skip" text at 75% opacity (subtle shadow for legibility, no border/box)
        const float sh = std::max(1.2f, text_h * 0.06f);
        EmitTextCentered(out, text_cx + sh, cy + sh, text_h,
                         0.0f, 0.0f, 0.0f, 0.45f * base_a, label);
        EmitTextCentered(out, text_cx, cy, text_h,
                         1.0f, 1.0f, 1.0f, base_a, label);
        return;
    }

    // 3. Draw active touch buttons (Gameplay, Main Menu, Garage, or Editor)
    for (size_t i = 0; i < kButtonCount; i++) {
        if (!ButtonShown(i)) continue;
        // Hide Burnout visually (opacity 0) when moving fast or using Auto-Gas while keeping hitbox instant
        if (!editing && i == kIdxBurnout && BurnoutAutoHiddenLocked()) continue;
        float x0, y0, x1, y1;
        ButtonRect(i, x0, y0, x1, y1);
        const float cx = (x0 + x1) * 0.5f;
        const float cy = (y0 + y1) * 0.5f;
        const float bw = x1 - x0;
        const float bh = y1 - y0;

        const bool hidden = g_layout[i].hidden;
        const bool on = !editing && g_pressed[i];
        const bool stick_active = !editing && i == kIdxSteerStick &&
                                  (std::fabs(g_stick_raw_x) > 0.01f || std::fabs(g_stick_raw_y) > 0.01f);
        const bool pressed_vis = on || stick_active;
        const float press_opacity = pressed_vis ? std::min(1.0f, g_opacity + 0.10f) : g_opacity;
        const float eff_vis = (hidden ? 0.32f : 1.0f) * press_opacity * fade_alpha;
        const float press_scale = on ? 0.94f : 1.0f;

        const float dx0 = cx - bw * 0.5f * press_scale;
        const float dy0 = cy - bh * 0.5f * press_scale;
        const float dx1 = cx + bw * 0.5f * press_scale;
        const float dy1 = cy + bh * 0.5f * press_scale;

        const SvgIcon icon = ActiveIconForButton(i);
        const bool is_bike = (ctx == game::UiContext::Gameplay) &&
                             game::Telemetry().is_bike.load(std::memory_order_relaxed);

        if (i == kIdxSteerStick) {
            // Native SDF Analog Steering Thumbstick (sleek thin Outline style + NFSU2 lime active glow)
            const float rad = std::min(bw, bh) * 0.5f;
            const float rim_r = stick_active ? 0.784f : 1.0f;
            const float rim_g = stick_active ? 0.941f : 1.0f;
            const float rim_b = stick_active ? 0.533f : 1.0f;
            const float rim_a = (stick_active ? 0.98f : 0.88f) * eff_vis;
            EmitPanel(out, x0, y0, x1, y1, 0.04f, 0.05f, 0.07f, 0.20f * eff_vis, rad,
                      stick_active ? th * 0.92f : th * 0.72f, rim_r, rim_g, rim_b, rim_a);

            // Subtle directional guide chevrons inside the ring (adds ^ / v on bikes for wheelie/tuck)
            const float chev_a = 0.50f * eff_vis;
            EmitTextCentered(out, cx - rad * 0.68f, cy, rad * 0.34f, 1.0f, 1.0f, 1.0f, chev_a, "<");
            EmitTextCentered(out, cx + rad * 0.68f, cy, rad * 0.34f, 1.0f, 1.0f, 1.0f, chev_a, ">");
            if (is_bike || IsMenuLike(ctx)) {
                EmitTextCentered(out, cx, cy - rad * 0.66f, rad * 0.30f, 1.0f, 1.0f, 1.0f, chev_a, "^");
                EmitTextCentered(out, cx, cy + rad * 0.66f, rad * 0.30f, 1.0f, 1.0f, 1.0f, chev_a, "v");
            }

            // Animated inner thumb knob (2D movement for both steering & bike wheelie/tuck!)
            const float knob_r = rad * 0.42f;
            const float kx = cx + (editing ? 0.0f : g_stick_raw_x * (rad - knob_r));
            const float ky = cy + (editing ? 0.0f : g_stick_raw_y * (rad - knob_r));
            const float kf_a = (stick_active ? 0.42f : 0.24f) * eff_vis;
            EmitPanel(out, kx - knob_r, ky - knob_r, kx + knob_r, ky + knob_r,
                      0.96f, 0.97f, 1.00f, kf_a, knob_r,
                      th * 0.78f, rim_r, rim_g, rim_b, std::min(1.0f, eff_vis * 1.05f));
        } else if (i == kIdxModeSwap) {
            // Top-right Mode Swap button (clean transparent thin Outline matching SVG buttons & opacity)
            const float rad = std::min(dx1 - dx0, dy1 - dy0) * 0.5f;
            const float fill_a = (on ? 0.16f : 0.0f) * eff_vis;
            const float ink_r = on ? 0.784f : 1.0f;
            const float ink_g = on ? 0.941f : 1.0f;
            const float ink_b = on ? 0.533f : 1.0f;
            const float rim_a = (on ? 0.98f : 0.90f) * eff_vis;
            EmitPanel(out, dx0, dy0, dx1, dy1, 1.0f, 1.0f, 1.0f, fill_a, rad,
                      th * 0.65f, ink_r, ink_g, ink_b, rim_a);

            if (EffectiveAnalogMode()) {
                const float outer_r = rad * 0.48f;
                const float inner_r = rad * 0.17f;
                EmitPanel(out, cx - outer_r, cy - outer_r, cx + outer_r, cy + outer_r,
                          0, 0, 0, 0, outer_r, th * 0.65f, ink_r, ink_g, ink_b, 0.92f * eff_vis);
                EmitPanel(out, cx - inner_r, cy - inner_r, cx + inner_r, cy + inner_r,
                          ink_r, ink_g, ink_b, 0.92f * eff_vis, inner_r);
            } else {
                EmitTextCentered(out, cx - rad * 0.23f, cy, rad * 0.78f, ink_r, ink_g, ink_b, 0.92f * eff_vis, "<");
                EmitTextCentered(out, cx + rad * 0.23f, cy, rad * 0.78f, ink_r, ink_g, ink_b, 0.92f * eff_vis, ">");
            }
        } else {
            // Default Gas is always the clean primary white outline.
            // ONLY when a race is genuinely about to start (3-2-1 countdown active) and Auto Burnout is enabled,
            // render the green-colored Gas button (no floating BURNOUT/LAUNCH label).
            const bool race_about_to_start =
                !editing && i == kIdxGas && ctx == game::UiContext::Gameplay &&
                game::Opt().auto_burnout &&
                game::Telemetry().race_countdown.load(std::memory_order_relaxed);
            const bool gas_locked_vis = !editing && i == kIdxGas && ctx == game::UiContext::Gameplay && g_auto_gas;
            if (race_about_to_start) {
                const float pulse = 0.5f + 0.5f * std::sin(float(now % 6283u) * 0.008f);
                const float glow_pad = th * (on ? 3.2f : (2.0f + pulse * 1.2f));
                const float gr = 0.30f;
                const float gg = 0.96f;
                const float gb = 0.48f;
                const float ga = (on ? 0.92f : (0.55f + pulse * 0.32f)) * eff_vis;
                EmitPanel(out, dx0 - glow_pad, dy0 - glow_pad, dx1 + glow_pad, dy1 + glow_pad,
                          gr, gg, gb, (on ? 0.20f : (0.08f + pulse * 0.08f)) * eff_vis,
                          bw * 0.28f + glow_pad * 0.4f, th * 1.15f, gr, gg, gb, ga);
            }

            const bool turbo_morph = !editing && (i == kIdxNitro) && ctx == game::UiContext::Gameplay &&
                                     game::Telemetry().turbo_ready.load(std::memory_order_relaxed);
            if (turbo_morph && !(g_tut_dim > 0.005f && g_tut_visual == TutKind::Turbo)) {
                const float trad = std::max(bw, bh) * 0.5f;
                EmitButtonFlashEffect(out, cx, cy, trad, h, now,
                                      0.25f, 0.78f, 1.00f, std::min(1.0f, eff_vis + 0.15f));
            }

            const AtlasUv& uv = g_atlas_uv[skin][static_cast<size_t>(icon)];
            if (atlas_ok && uv.valid) {
                float tr = 1.0f, tg = 1.0f, tb = 1.0f, ta = std::min(1.0f, eff_vis);
                float qx0 = dx0, qy0 = dy0, qx1 = dx1, qy1 = dy1;
                if (turbo_morph) {
                    const float pulse = 0.5f + 0.5f * std::sin(float(now % 6283u) * 0.007f);
                    const float bscale = on ? press_scale : (1.0f + 0.06f * pulse);
                    qx0 = cx - bw * 0.5f * bscale;
                    qy0 = cy - bh * 0.5f * bscale;
                    qx1 = cx + bw * 0.5f * bscale;
                    qy1 = cy + bh * 0.5f * bscale;
                    tr = 0.28f;
                    tg = 0.80f;
                    tb = 1.00f;
                    ta = std::min(1.0f, eff_vis + 0.30f);
                } else if (race_about_to_start) {
                    tr = on ? 0.55f : 0.42f;
                    tg = 1.00f;
                    tb = on ? 0.65f : 0.54f;
                    ta = std::min(1.0f, eff_vis + (gas_locked_vis ? 0.30f : 0.08f));
                } else if (gas_locked_vis) {
                    tr = 0.784f;
                    tg = 0.941f;
                    tb = 0.533f;
                    ta = std::min(1.0f, eff_vis + 0.30f);
                } else if (!editing && i == kIdxQuickChat && g_quick_chat_open) {
                    tr = 0.42f;
                    tg = 1.00f;
                    tb = 0.58f;
                    ta = std::min(1.0f, eff_vis + 0.25f);
                } else if (!editing && i == kIdxHydraulics &&
                           game::Telemetry().hydraulics_active.load(std::memory_order_relaxed)) {
                    tr = 1.00f;
                    tg = 0.86f;
                    tb = 0.36f;
                    ta = std::min(1.0f, eff_vis + 0.25f);
                }
                out.push_back(Quad{qx0, qy0, qx1, qy1, uv.u0, uv.v0, uv.u1, uv.v1,
                                   tr, tg, tb, ta, 0, 0, 0, 0, 0, 0, 0u});
            } else {
                EmitPanel(out, dx0, dy0, dx1, dy1,
                          on ? 0.9f : 0.08f, on ? 0.9f : 0.09f, on ? 0.95f : 0.12f, (on ? 0.42f : 0.55f) * eff_vis,
                          std::min(bw, bh) * 0.25f, th, 1.0f, 1.0f, 1.0f, 0.8f * eff_vis);
            }

            // Animated clockwise circular progress ring while holding Map button (same style as FMV skip!)
            if (!editing && i == kIdxMap && g_map_hold_progress > 0.01f) {
                const float prog = g_map_hold_progress;
                const float pulse = 1.0f + prog * 0.09f;
                const float ring_r = std::max(bw, bh) * 0.5f * 1.24f * pulse;
                const float vis_a = fade_alpha * std::max(0.65f, g_opacity);
                EmitRing(out, cx, cy, ring_r, std::max(3.5f, h * 0.0075f), prog,
                         1.0f, 0.88f, 0.38f, 0.98f * vis_a,
                         1.0f, 1.0f, 1.0f, 0.32f * vis_a);
            }
        }

        if (editing) {
            if (int(i) == g_selected) {
                const float pad = th * 2.5f;
                // Exact NFSU2 picked-control warm gold highlight border (#FFD18A)
                EmitPanel(out, x0 - pad, y0 - pad, x1 + pad, y1 + pad,
                          1.000f, 0.820f, 0.541f, 0.14f, std::min(bw, bh) * 0.28f + pad * 0.5f,
                          th * 1.45f, 1.000f, 0.820f, 0.541f, 0.96f);
            } else if (hidden) {
                EmitPanel(out, x0, y0, x1, y1,
                          0.95f, 0.28f, 0.24f, 0.14f, std::min(bw, bh) * 0.24f,
                          th * 0.9f, 0.98f, 0.36f, 0.32f, 0.78f);
            }

            // Show crisp button name label while editing layout (Gas, Brake, Handbrake, Map, etc.)
            const char* btn_lbl = kButtons[i].label;
            if (btn_lbl && btn_lbl[0]) {
                const float s = UiScale(w, h);
                const float txt_h = std::clamp(11.0f * s, 14.0f, h * 0.026f);
                const float tw = MeasureTextWidth(txt_h, btn_lbl);
                const float pill_w = std::max(tw + 14.0f * s, 38.0f * s);
                const float pill_h = txt_h * 1.48f;
                const float margin = 4.0f * s;
                const float lx = std::clamp(cx, pill_w * 0.5f + margin,
                                            std::max(pill_w * 0.5f + margin, w - pill_w * 0.5f - margin));
                float ly = y1 + pill_h * 0.5f + 4.0f * s;
                if (ly + pill_h * 0.5f > h - margin) {
                    ly = y0 - pill_h * 0.5f - 4.0f * s;
                }
                ly = std::clamp(ly, pill_h * 0.5f + margin,
                                std::max(pill_h * 0.5f + margin, h - pill_h * 0.5f - margin));

                const bool sel = (int(i) == g_selected);
                const float br = sel ? 1.000f : (hidden ? 0.98f : 1.0f);
                const float bg = sel ? 0.820f : (hidden ? 0.36f : 1.0f);
                const float bb = sel ? 0.541f : (hidden ? 0.32f : 1.0f);
                const float ba = sel ? 0.95f : (hidden ? 0.78f : 0.42f);
                const float ta = sel ? 1.00f : (hidden ? 0.85f : 0.94f);
                EmitPanel(out, lx - pill_w * 0.5f, ly - pill_h * 0.5f, lx + pill_w * 0.5f, ly + pill_h * 0.5f,
                          0.055f, 0.075f, 0.110f, 0.88f, pill_h * 0.45f,
                          std::max(1.2f, 1.1f * s), br, bg, bb, ba);
                EmitTextCentered(out, lx, ly, txt_h, br, bg, bb, ta, btn_lbl);
            }
        }
    }

    // 3b. PUBG-style Auto-Gas vertical line trace + rounded Auto-Gas circle icon (Gameplay & Layout Editor)
    {
        bool gas_drag_up = false;
        bool gas_armed = false;
        for (const Finger& f : g_fingers) {
            if (f.role == Role::Button && f.from_gas && f.gas_drag_up) {
                gas_drag_up = true;
                gas_armed |= f.gas_armed;
            }
        }
        const bool show_editor = editing && !g_edit_menu_tab && g_selected == int(kIdxGas) && !g_layout[kIdxGas].hidden;
        const bool show_play = !editing && ctx == game::UiContext::Gameplay && ButtonShown(kIdxGas) &&
                               (gas_drag_up || g_auto_gas);
        if (show_editor || show_play) {
            const AutoGasTarget ag = ComputeAutoGasTarget();
            const float s = UiScale(w, h);
            const bool active_highlight = show_editor ? g_auto_gas_editing_drag : (gas_armed || g_auto_gas);
            const float play_opacity = std::min(1.0f, g_opacity + (g_auto_gas ? 0.30f : 0.0f));
            const float vis_a = show_editor ? 0.96f : (fade_alpha * play_opacity);

            const float cr = active_highlight ? 0.784f : (show_editor ? 1.000f : 1.0f);
            const float cg = active_highlight ? 0.941f : (show_editor ? 0.820f : 1.0f);
            const float cb = active_highlight ? 0.533f : (show_editor ? 0.541f : 1.0f);

            // Vertical segmented trace line connecting top of Gas button up to rounded Auto-Gas circle
            if (show_editor || gas_drag_up) {
                const float y_bot = ag.gy0 - 4.0f * s;
                const float y_top = ag.cy + ag.r + 4.0f * s;
                const float span = y_bot - y_top;
                if (span > 6.0f * s) {
                    const float line_hw = std::max(1.4f, 1.8f * s);
                    const float step = std::max(10.0f * s, span / 5.0f);
                    const float dash_len = step * 0.56f;
                    const float line_a = (active_highlight ? 0.92f : 0.68f) * vis_a;
                    for (float y = y_top; y + 2.0f * s < y_bot; y += step) {
                        const float y2 = std::min(y + dash_len, y_bot);
                        EmitPanel(out, ag.cx - line_hw, y, ag.cx + line_hw, y2,
                                  cr, cg, cb, line_a, line_hw);
                    }
                }
            }

            // Bold rounded Auto-Gas circle with centered 3-bar hamburger icon (solid fill when active)
            const bool solid_active = !show_editor && (gas_armed || g_auto_gas);
            const float fill_a = solid_active ? std::min(1.0f, vis_a * 0.98f)
                                              : ((active_highlight ? 0.28f : 0.16f) * vis_a);
            const float rim_a = (active_highlight ? 0.98f : 0.88f) * vis_a;
            const float ring_th = std::max(3.2f, th * (active_highlight ? 2.15f : 1.75f));
            EmitPanel(out, ag.cx - ag.r, ag.cy - ag.r, ag.cx + ag.r, ag.cy + ag.r,
                      solid_active ? cr : (active_highlight ? cr * 0.25f : 0.04f),
                      solid_active ? cg : (active_highlight ? cg * 0.25f : 0.05f),
                      solid_active ? cb : (active_highlight ? cb * 0.25f : 0.08f),
                      fill_a, ag.r, ring_th, cr, cg, cb, rim_a);

            const float bar_hw = ag.r * 0.44f;
            const float bar_hh = std::max(1.8f, ag.r * 0.085f);
            const float bar_sp = ag.r * 0.28f;
            const float bar_a = std::min(1.0f, rim_a);
            const float bar_r = solid_active ? 0.06f : cr;
            const float bar_g = solid_active ? 0.09f : cg;
            const float bar_b = solid_active ? 0.04f : cb;
            for (int k = -1; k <= 1; ++k) {
                const float ly = ag.cy + float(k) * bar_sp;
                EmitPanel(out, ag.cx - bar_hw, ly - bar_hh, ag.cx + bar_hw, ly + bar_hh,
                          bar_r, bar_g, bar_b, bar_a, bar_hh);
            }

            // In Layout Editor, show crisp "AUTO GAS" drag-range label above the circle
            if (show_editor) {
                const float lbl_h = std::clamp(10.5f * s, 13.0f, h * 0.024f);
                const char* ltxt = "AUTO GAS";
                const float pw = MeasureTextWidth(lbl_h, ltxt) + 12.0f * s;
                const float ph = lbl_h * 1.45f;
                const float lx = std::clamp(ag.cx, pw * 0.5f + 4.0f * s,
                                            std::max(pw * 0.5f + 4.0f * s, w - pw * 0.5f - 4.0f * s));
                const float ly = std::max(ph * 0.5f + 4.0f * s, ag.cy - ag.r - ph * 0.5f - 5.0f * s);
                EmitPanel(out, lx - pw * 0.5f, ly - ph * 0.5f, lx + pw * 0.5f, ly + ph * 0.5f,
                          0.055f, 0.075f, 0.110f, 0.90f, ph * 0.45f,
                          std::max(1.2f, 1.1f * s), cr, cg, cb, 0.92f);
                EmitTextCentered(out, lx, ly, lbl_h, cr, cg, cb, 0.98f, ltxt);
            }
        }
    }

    // 4. Radio swipe & Steering Mode capsule toast (Roboto, matches layout button opacity)
    if (!editing && (now < g_mode_toast_until || (ctx == game::UiContext::Gameplay && now < g_radio_toast_until))) {
        const bool is_mode = (now < g_mode_toast_until);
        const uint64_t until = is_mode ? g_mode_toast_until : g_radio_toast_until;
        const float dur = is_mode ? 1200.0f : float(kToastMs);
        const float remain = float(until - now) / dur;
        const float alpha = std::clamp(remain * 1.5f, 0.0f, 1.0f) * fade_alpha * g_opacity;
        const char* msg = is_mode ? g_mode_toast : ((g_radio_toast_dir > 0) ? "Radio  >" : "<  Radio");
        const float ty = is_mode ? h * 0.16f : h * 0.88f;
        const float pw = is_mode ? h * 0.52f : h * 0.24f;
        const float ph = h * 0.068f;
        EmitPanel(out, w * 0.5f - pw * 0.5f, ty - ph * 0.5f, w * 0.5f + pw * 0.5f, ty + ph * 0.5f,
                  0.063f, 0.086f, 0.125f, 0.88f * alpha, ph * 0.48f,
                  th * 1.1f, 0.784f, 0.941f, 0.533f, 0.85f * alpha);
        EmitTextCentered(out, w * 0.5f, ty, h * 0.032f,
                         0.784f, 0.941f, 0.533f, 0.98f * alpha, msg);
    }

    // 4b. First-time mobile interactive spotlight (Turbo/Special/Flash 10% slow-mo, Launch countdown highlight)
    if (!editing && g_tut_dim > 0.005f && g_tut_visual != TutKind::None && ctx == game::UiContext::Gameplay) {
        const float e = g_tut_dim * g_tut_dim * (3.0f - 2.0f * g_tut_dim);
        const size_t tidx = TutTargetIdx(g_tut_visual);
        if (tidx < kButtonCount) {
            float tx0, ty0, tx1, ty1;
            ButtonRect(tidx, tx0, ty0, tx1, ty1);
            const float tcx = (tx0 + tx1) * 0.5f;
            const float tcy = (ty0 + ty1) * 0.5f;
            const float tbw = tx1 - tx0;
            const float tbh = ty1 - ty0;
            const float trad = std::max(tbw, tbh) * 0.5f;

            // Smooth full-screen dim layer underneath the spotlighted button (lighter during 3-2-1 countdown)
            const float dim_alpha = (g_tut_visual == TutKind::Launch) ? 0.46f : 0.62f;
            EmitPanel(out, 0.0f, 0.0f, w, h, 0.02f, 0.03f, 0.06f, dim_alpha * e, 0.0f);

            // Accent color & contextual title
            float ar = 0.28f, ag = 0.92f, ab = 1.00f;
            const char* title = "SLIPSTREAM TURBO READY";
            const char* sub = "Tap to Boost";
            if (g_tut_visual == TutKind::Special) {
                const int8_t st = game::Telemetry().special_type.load(std::memory_order_relaxed);
                if (st == 0) {
                    ar = 0.28f; ag = 0.88f; ab = 1.00f;
                    title = "ZONE READY";
                } else if (st == 1) {
                    ar = 1.00f; ag = 0.44f; ab = 0.22f;
                    title = "AGRO READY";
                } else if (st == 2) {
                    ar = 1.00f; ag = 0.82f; ab = 0.24f;
                    title = "ROAR READY";
                } else {
                    ar = 1.00f; ag = 0.84f; ab = 0.30f;
                    title = "SPECIAL READY";
                }
                sub = "Tap to Activate";
            } else if (g_tut_visual == TutKind::Flash) {
                ar = 1.00f; ag = 0.90f; ab = 0.42f;
                title = "CHALLENGE RIVAL";
                sub = "Tap Flash to Start Race";
            } else if (g_tut_visual == TutKind::Launch) {
                ar = 1.00f; ag = 0.56f; ab = 0.18f;
                if (game::Opt().auto_burnout) {
                    title = "AUTO BURNOUT";
                    sub = "Hold Gas on Countdown";
                } else {
                    title = "BURNOUT LAUNCH";
                    sub = "Hold on Countdown";
                }
            }

            const float pulse = 0.5f + 0.5f * std::sin(float(now % 6283u) * 0.007f);
            const float halo_r = EmitButtonFlashEffect(out, tcx, tcy, trad, h, now, ar, ag, ab, e);

            // Re-render the target button icon on top of the dim layer at full brightness with gentle pulse
            const float bscale = 1.0f + 0.06f * pulse;
            const float bx0 = tcx - tbw * 0.5f * bscale;
            const float by0 = tcy - tbh * 0.5f * bscale;
            const float bx1 = tcx + tbw * 0.5f * bscale;
            const float by1 = tcy + tbh * 0.5f * bscale;
            const SvgIcon ticon = (g_tut_visual == TutKind::Turbo) ? SvgIcon::Turbo : ActiveIconForButton(tidx);
            const AtlasUv& tuv = g_atlas_uv[skin][static_cast<size_t>(ticon)];
            if (atlas_ok && tuv.valid) {
                out.push_back(Quad{bx0, by0, bx1, by1, tuv.u0, tuv.v0, tuv.u1, tuv.v1,
                                   0.55f + 0.45f * ar, 0.55f + 0.45f * ag, 0.55f + 0.45f * ab, e,
                                   0, 0, 0, 0, 0, 0, 0u});
            }

            // Sleek floating callout card beside the glowing button (clamped inside screen bounds)
            const float s = UiScale(w, h);
            const float title_h = std::clamp(13.0f * s, 16.0f, h * 0.030f);
            const float sub_h = std::clamp(11.0f * s, 14.0f, h * 0.025f);
            const float pad_x = 14.0f * s;
            const float pad_y = 9.0f * s;
            const float gap_y = 4.0f * s;
            const float card_w = std::max(MeasureTextWidth(title_h, title), MeasureTextWidth(sub_h, sub)) + pad_x * 2.0f;
            const float card_h = title_h + sub_h + gap_y + pad_y * 2.0f;
            const float margin = 14.0f * s;

            float card_x0 = (tcx > w * 0.5f) ? (tcx - halo_r - 16.0f * s - card_w) : (tcx + halo_r + 16.0f * s);
            card_x0 = std::clamp(card_x0, margin, std::max(margin, w - card_w - margin));
            float card_y0 = std::clamp(tcy - card_h * 0.5f, margin, std::max(margin, h - card_h - margin));

            EmitPanel(out, card_x0, card_y0, card_x0 + card_w, card_y0 + card_h,
                      0.055f, 0.075f, 0.115f, 0.92f * e, 12.0f * s,
                      std::max(1.5f, 1.6f * s), ar, ag, ab, 0.92f * e);
            const float card_cx = card_x0 + card_w * 0.5f;
            EmitTextCentered(out, card_cx, card_y0 + pad_y + title_h * 0.5f, title_h,
                             ar, ag, ab, 0.98f * e, title);
            EmitTextCentered(out, card_cx, card_y0 + pad_y + title_h + gap_y + sub_h * 0.5f, sub_h,
                             1.0f, 1.0f, 1.0f, 0.92f * e, sub);
        }
    }

    // 4c. First-time Garage drag-to-rotate non-blocking visual cue: solid circle sweeping left/right with traces
    if (!editing && g_garage_hint_alpha > 0.005f && ctx == game::UiContext::Garage) {
        const float a = g_garage_hint_alpha * g_garage_hint_alpha * (3.0f - 2.0f * g_garage_hint_alpha);
        const float s = UiScale(w, h);
        const float phase = float(now % 2200u) / 2200.0f * 6.2831853f;
        const float sweep = std::sin(phase);
        const float vel = std::cos(phase);
        const float px = w * 0.50f;
        const float py = h * 0.76f;
        const float half_span = 64.0f * s;
        const float dot_r = 10.5f * s;
        const float dot_x = px + sweep * half_span;

        // Horizontal segmented trace dashes along the swipe path
        const float dash_hh = std::max(1.5f, 1.8f * s);
        const float x_start = px - half_span;
        const float x_end = px + half_span;
        const float step = std::max(12.0f * s, (x_end - x_start) / 7.0f);
        const float dash_len = step * 0.52f;
        for (float x = x_start; x + 2.0f * s < x_end; x += step) {
            const float x2 = std::min(x + dash_len, x_end);
            EmitPanel(out, x, py - dash_hh, x2, py + dash_hh,
                      1.00f, 1.00f, 1.00f, 0.32f * a, dash_hh);
        }

        // Dynamic trailing ghost trace circles behind the moving direction
        const float speed_factor = std::fabs(vel);
        for (int t = 4; t >= 1; --t) {
            const float lag_x = dot_x - vel * float(t) * (10.5f * s);
            const float lag_r = dot_r * (1.0f - 0.16f * float(t));
            const float lag_a = (0.44f - 0.085f * float(t)) * speed_factor * a;
            if (lag_a > 0.01f && lag_r > 1.0f) {
                EmitPanel(out, lag_x - lag_r, py - lag_r, lag_x + lag_r, py + lag_r,
                          1.00f, 1.00f, 1.00f, lag_a, lag_r);
            }
        }

        // Solid white circle gliding left <-> right
        EmitPanel(out, dot_x - dot_r, py - dot_r, dot_x + dot_r, py + dot_r,
                  1.00f, 1.00f, 1.00f, 0.96f * a, dot_r);
    }

    // 4d. First-time Full City Map top-left < > Switch City arrow glow + callout pill
    if (!editing && g_city_hint_alpha > 0.005f && ctx == game::UiContext::MainMenu &&
        game::Telemetry().in_city_map.load(std::memory_order_relaxed)) {
        const float a = g_city_hint_alpha * g_city_hint_alpha * (3.0f - 2.0f * g_city_hint_alpha);
        const float pulse = 0.5f + 0.5f * std::sin(float(now % 6283u) * 0.007f);
        const float s = UiScale(w, h);
        float lx0, ly0, lx1, ly1, rx0, ry0, rx1, ry1;
        ButtonRect(kIdxCityLeft, lx0, ly0, lx1, ly1);
        ButtonRect(kIdxCityRight, rx0, ry0, rx1, ry1);

        for (int k = 0; k < 2; ++k) {
            const float bx0 = (k == 0) ? lx0 : rx0;
            const float by0 = (k == 0) ? ly0 : ry0;
            const float bx1 = (k == 0) ? lx1 : rx1;
            const float by1 = (k == 0) ? ly1 : ry1;
            const float bcx = (bx0 + bx1) * 0.5f;
            const float bcy = (by0 + by1) * 0.5f;
            const float br = std::max(bx1 - bx0, by1 - by0) * 0.5f;
            const float halo = br * (1.22f + 0.08f * pulse);
            EmitPanel(out, bcx - halo, bcy - halo, bcx + halo, bcy + halo,
                      0.28f, 0.90f, 1.00f, (0.18f + 0.12f * pulse) * a, halo);
            EmitRing(out, bcx, bcy, br * (1.08f + 0.05f * pulse), std::max(3.5f, h * 0.007f), 1.0f,
                     0.28f, 0.92f, 1.00f, 0.95f * a, 1.0f, 1.0f, 1.0f, 0.12f * a);
        }

        const char* ctxt = "SWITCH CITY";
        const float th_txt = std::clamp(11.5f * s, 14.0f, h * 0.025f);
        const float pw = MeasureTextWidth(th_txt, ctxt) + 22.0f * s;
        const float ph = th_txt + 14.0f * s;
        const float group_cx = (lx0 + rx1) * 0.5f;
        const float px = std::clamp(group_cx, pw * 0.5f + 10.0f * s, w - pw * 0.5f - 10.0f * s);
        const float py = std::max(ly1, ry1) + ph * 0.5f + 10.0f * s;
        EmitPanel(out, px - pw * 0.5f, py - ph * 0.5f, px + pw * 0.5f, py + ph * 0.5f,
                  0.055f, 0.075f, 0.115f, 0.90f * a, ph * 0.5f,
                  std::max(1.4f, 1.5f * s), 0.28f, 0.90f, 1.00f, 0.90f * a);
        EmitTextCentered(out, px, py, th_txt, 0.45f, 0.95f, 1.00f, 0.98f * a, ctxt);
    }

    // 4e. First-time Bike Lean Steering non-blocking glow (~100 km/h when Auto Weight Transfer is OFF)
    if (!editing && g_bike_hint_alpha > 0.005f && ctx == game::UiContext::Gameplay &&
        game::Telemetry().is_bike.load(std::memory_order_relaxed) && !game::Opt().auto_weight_transfer) {
        const float a = g_bike_hint_alpha * g_bike_hint_alpha * (3.0f - 2.0f * g_bike_hint_alpha);
        const bool analog = EffectiveAnalogMode();
        const auto flash_idx = [&](size_t idx, float r, float g, float b) {
            if (!ButtonShown(idx)) return;
            float bx0, by0, bx1, by1;
            ButtonRect(idx, bx0, by0, bx1, by1);
            const float bcx = (bx0 + bx1) * 0.5f;
            const float bcy = (by0 + by1) * 0.5f;
            const float brad = std::max(bx1 - bx0, by1 - by0) * 0.5f;
            EmitButtonFlashEffect(out, bcx, bcy, brad, h, now, r, g, b, a);
        };
        flash_idx(kIdxWeightTransfer, 1.00f, 0.78f, 0.22f);
        if (analog) {
            flash_idx(kIdxSteerStick, 0.28f, 0.92f, 1.00f);
        } else {
            flash_idx(kIdxSteerLeft, 0.28f, 0.92f, 1.00f);
            flash_idx(kIdxSteerRight, 0.28f, 0.92f, 1.00f);
        }

        const float s = UiScale(w, h);
        const char* title = "BIKE LEAN STEERING";
        const char* sub = analog ? "Hold Weight Transfer + Move Stick" : "Hold Weight Transfer + Steer Arrows";
        const float title_h = std::clamp(13.0f * s, 16.0f, h * 0.030f);
        const float sub_h = std::clamp(11.0f * s, 14.0f, h * 0.025f);
        const float pad_x = 14.0f * s;
        const float pad_y = 9.0f * s;
        const float gap_y = 4.0f * s;
        const float card_w = std::max(MeasureTextWidth(title_h, title), MeasureTextWidth(sub_h, sub)) + pad_x * 2.0f;
        const float card_h = title_h + sub_h + gap_y + pad_y * 2.0f;
        const float card_cx = w * 0.50f;
        const float card_cy = std::max(h * 0.16f, 62.0f * s + card_h * 0.5f);
        EmitPanel(out, card_cx - card_w * 0.5f, card_cy - card_h * 0.5f,
                  card_cx + card_w * 0.5f, card_cy + card_h * 0.5f,
                  0.055f, 0.075f, 0.115f, 0.92f * a, 12.0f * s,
                  std::max(1.5f, 1.6f * s), 0.28f, 0.92f, 1.00f, 0.92f * a);
        EmitTextCentered(out, card_cx, card_cy - (sub_h + gap_y) * 0.5f, title_h,
                         1.00f, 0.84f, 0.34f, 0.98f * a, title);
        EmitTextCentered(out, card_cx, card_cy + (title_h + gap_y) * 0.5f, sub_h,
                         0.85f, 0.96f, 1.00f, 0.96f * a, sub);
    }

    // 5. Exact NFSU2 RacingControlsView Floating Draggable Layout Editor Card (563x96dp, 44x80dp Hamburger Box)
    if (editing) {
        const EditorCard c = ComputeEditorCard();
        const float s = c.s;
        const float card_r = 16.0f * s;
        const float grip_r = 12.0f * s;
        const float btn_r = 14.0f * s;
        const float border_w = std::max(1.5f, 1.5f * s);

        // Exact NFSU2 card fill (#EE141C24 dragging / #DD101620 idle) + lime border (#C8F088) when dragging
        EmitPanel(out, c.card[0], c.card[1], c.card[2], c.card[3],
                  g_bar_dragging ? 0.078f : 0.063f,
                  g_bar_dragging ? 0.110f : 0.086f,
                  g_bar_dragging ? 0.141f : 0.125f,
                  g_bar_dragging ? 0.93f : 0.87f, card_r,
                  border_w,
                  g_bar_dragging ? 0.784f : 1.0f,
                  g_bar_dragging ? 0.941f : 1.0f,
                  g_bar_dragging ? 0.533f : 1.0f,
                  g_bar_dragging ? 1.00f : 0.33f);

        // Exact NFSU2 44x80dp bordered Drag Handle Box + bold Google-Icons Hamburger (RacingControlsView:789-794, 927-937)
        EmitPanel(out, c.grip[0], c.grip[1], c.grip[2], c.grip[3],
                  g_bar_dragging ? 0.784f : 1.0f,
                  g_bar_dragging ? 0.941f : 1.0f,
                  g_bar_dragging ? 0.533f : 1.0f,
                  g_bar_dragging ? 0.33f : 0.20f, grip_r,
                  border_w,
                  g_bar_dragging ? 0.784f : 1.0f,
                  g_bar_dragging ? 0.941f : 1.0f,
                  g_bar_dragging ? 0.533f : 1.0f,
                  g_bar_dragging ? 1.00f : 0.40f);
        {
            const float gw = c.grip[2] - c.grip[0];
            const float gh = c.grip[3] - c.grip[1];
            const float gx = 0.5f * (c.grip[0] + c.grip[2]);
            const float gy = 0.5f * (c.grip[1] + c.grip[3]);
            const float bar_hw = gw * 0.26f;  // barW = area.width() * 0.52f
            const float bar_hh = std::max(1.5f * s, gh * 0.0275f);  // barH = max(3dp, area.height() * 0.055f)
            const float bar_sp = gh * 0.22f;  // spacing = area.height() * 0.22f
            const float gr = g_bar_dragging ? 0.784f : 1.0f;
            const float gg = g_bar_dragging ? 0.941f : 1.0f;
            const float gb = g_bar_dragging ? 0.533f : 1.0f;
            for (int k = -1; k <= 1; ++k) {
                const float ly = gy + float(k) * bar_sp;
                EmitPanel(out, gx - bar_hw, ly - bar_hh, gx + bar_hw, ly + bar_hh,
                          gr, gg, gb, 1.0f, bar_hh);
            }
        }

        const bool has_sel = (g_selected >= 0 && size_t(g_selected) < kButtonCount);
        const bool can_hide = Hideable(g_selected);
        const bool sel_hidden = has_sel && g_layout[size_t(g_selected)].hidden;

        auto draw_nfsu2_btn = [&](int idx, const char* label, float txt_h,
                                  float fr, float fg, float fb, float fa,
                                  float sr, float sg, float sb, float sa,
                                  float tr, float tg, float tb, float ta) {
            const float* r = c.btns[idx];
            EmitPanel(out, r[0], r[1], r[2], r[3], fr, fg, fb, fa, btn_r,
                      border_w, sr, sg, sb, sa);
            EmitTextCentered(out, 0.5f * (r[0] + r[2]), 0.5f * (r[1] + r[3]),
                             txt_h, tr, tg, tb, ta, label);
        };

        // Exact NFSU2 RacingControlsView.drawToolbarButton font proportions (12dp labels, 20dp +/-)
        const float lbl_h = 13.5f * s;
        const float sym_h = 22.0f * s;

        // Row 1 (5 controls): - | + | SNAP ON/OFF | HIDE/SHOW | IN GAME / MENU
        const float row1_lbl_h = 12.2f * s;
        draw_nfsu2_btn(kEdMinus, "-", sym_h,
                       0.118f, 0.157f, 0.212f, has_sel ? 0.88f : 0.56f,
                       1.0f, 1.0f, 1.0f, has_sel ? 0.40f : 0.20f,
                       1.0f, 1.0f, 1.0f, has_sel ? 1.00f : 0.42f);
        draw_nfsu2_btn(kEdPlus, "+", sym_h,
                       0.118f, 0.157f, 0.212f, has_sel ? 0.88f : 0.56f,
                       1.0f, 1.0f, 1.0f, has_sel ? 0.40f : 0.20f,
                       1.0f, 1.0f, 1.0f, has_sel ? 1.00f : 0.42f);
        draw_nfsu2_btn(kEdSnap, g_snap_grid ? "SNAP ON" : "SNAP OFF", row1_lbl_h,
                       0.086f, 0.145f, 0.204f, 0.88f,  0.353f, 0.784f, 0.980f, 0.67f,  0.353f, 0.784f, 0.980f, 1.00f);

        const bool show_green = can_hide ? sel_hidden : g_controls_hidden;
        const char* hide_lbl = can_hide ? (sel_hidden ? "SHOW CTRL" : "HIDE CTRL")
                                        : (g_controls_hidden ? "SHOW BUTTON" : "HIDE BUTTON");
        if (show_green) {
            draw_nfsu2_btn(kEdHide, hide_lbl, row1_lbl_h,
                           0.094f, 0.188f, 0.110f, 0.88f,  0.533f, 0.878f, 0.376f, 0.67f,  0.784f, 0.941f, 0.533f, 1.00f);
        } else {
            draw_nfsu2_btn(kEdHide, hide_lbl, row1_lbl_h,
                           0.157f, 0.125f, 0.094f, 0.88f,  1.000f, 0.718f, 0.302f, 0.67f,  1.000f, 0.718f, 0.302f, 1.00f);
        }
        draw_nfsu2_btn(kEdTab, g_edit_menu_tab ? "MENU" : "IN GAME", row1_lbl_h,
                       0.086f, 0.145f, 0.204f, 0.88f,  0.353f, 0.784f, 0.980f, 0.67f,  0.353f, 0.784f, 0.980f, 1.00f);

        // Row 2: Interactive NFSU2-style Opacity Slider (10% - 100%, live button transparency preview)
        {
            const float* ob = c.opacity_bar;
            const float* trk = c.slider_track;
            const float ocy = 0.5f * (ob[1] + ob[3]);
            const float ac_r = g_opacity_dragging ? 0.784f : 0.353f;
            const float ac_g = g_opacity_dragging ? 0.941f : 0.784f;
            const float ac_b = g_opacity_dragging ? 0.533f : 0.980f;
            EmitPanel(out, ob[0], ob[1], ob[2], ob[3],
                      0.078f, 0.118f, 0.165f, 0.88f, btn_r,
                      border_w, ac_r, ac_g, ac_b, g_opacity_dragging ? 0.92f : 0.55f);

            const float op_lbl_cx = 0.5f * (ob[0] + trk[0]) - 2.0f * s;
            EmitTextCentered(out, op_lbl_cx, ocy, 12.0f * s, ac_r, ac_g, ac_b, 0.96f, "OPACITY");

            const float trk_r = 0.5f * (trk[3] - trk[1]);
            const float t_val = std::clamp((g_opacity - 0.10f) / 0.90f, 0.0f, 1.0f);
            const float knob_x = trk[0] + t_val * (trk[2] - trk[0]);
            // Track background
            EmitPanel(out, trk[0], trk[1], trk[2], trk[3],
                      1.0f, 1.0f, 1.0f, 0.22f, trk_r);
            // Active filled track
            if (knob_x > trk[0] + 1.0f) {
                EmitPanel(out, trk[0], trk[1], knob_x, trk[3],
                          ac_r, ac_g, ac_b, 0.95f, trk_r);
            }
            // Crisp circular thumb knob
            const float kr = (g_opacity_dragging ? 10.5f : 9.0f) * s;
            EmitPanel(out, knob_x - kr, ocy - kr, knob_x + kr, ocy + kr,
                      1.0f, 1.0f, 1.0f, 1.0f, kr,
                      std::max(1.5f, 1.8f * s), ac_r, ac_g, ac_b, 1.0f);

            char pct_buf[16];
            std::snprintf(pct_buf, sizeof(pct_buf), "%d%%", int(std::lround(g_opacity * 100.0f)));
            const float pct_cx = 0.5f * (trk[2] + ob[2]) + 2.0f * s;
            EmitTextCentered(out, pct_cx, ocy, 12.5f * s, 1.0f, 1.0f, 1.0f, 0.96f, pct_buf);
        }

        // Row 3 (3 action buttons): RESET | CANCEL | SAVE
        draw_nfsu2_btn(kEdReset, "RESET", lbl_h,
                       0.094f, 0.125f, 0.157f, 0.88f,  1.0f, 1.0f, 1.0f, 0.27f,  1.0f, 1.0f, 1.0f, 0.78f);
        draw_nfsu2_btn(kEdCancel, "CANCEL", lbl_h,
                       0.196f, 0.094f, 0.106f, 0.88f,  0.941f, 0.376f, 0.420f, 0.67f,  0.980f, 0.560f, 0.580f, 1.00f);
        draw_nfsu2_btn(kEdSave, "SAVE", lbl_h,
                       0.094f, 0.188f, 0.110f, 0.88f,  0.533f, 0.878f, 0.376f, 0.67f,  0.784f, 0.941f, 0.533f, 1.00f);
    } else if (out.size() > 1u) {
        // Collapse alternating SDF/Tex button passes into at most 2 Vulkan draw calls (1 SDF + 1 Tex)
        // while preserving exact relative draw order within each pass (cuts 20-35 pipeline switches/frame!).
        std::stable_partition(out.begin(), out.end(), [](const Quad& q) { return q.mode != 0u; });
    }
}

bool LoadSkin(std::vector<uint8_t>& rgba, uint32_t& out_w, uint32_t& out_h) {
    constexpr uint32_t kAtlasW = 2048;
    constexpr uint32_t kAtlasH = 1536;
    constexpr uint32_t kPad = 4;

    rgba.assign(size_t(kAtlasW) * kAtlasH * 4u, 0u);
    uint32_t cur_x = kPad;
    uint32_t cur_y = kPad;
    uint32_t row_h = 0;
    int loaded_count = 0;

    for (uint32_t s = 0; s < kSkins; ++s) {
        for (size_t i = 0; i < kSvgIconCount; ++i) {
            const auto icon = static_cast<SvgIcon>(i);
            const SvgSpec& spec = kSvgSpecs[i];
            g_atlas_uv[s][i] = AtlasUv{};

            std::string svg;
            if (!ReadSvgFile(kSkinDirs[s], spec.file, svg)) {
                LOGW("touch: missing svg skins/mc3dr/%s/%s.svg", kSkinDirs[s], spec.file);
                continue;
            }
            AdaptRectangularSvg(icon, svg);

            auto doc = lunasvg::Document::loadFromData(svg.data(), svg.size());
            if (!doc) {
                LOGW("touch: failed to parse svg %s/%s.svg", kSkinDirs[s], spec.file);
                continue;
            }
            auto bmp = doc->renderToBitmap(spec.cell_w, spec.cell_h, 0x00000000u);
            if (!bmp.valid()) continue;
            bmp.convertToRGBA();

            if (cur_x + spec.cell_w + kPad > kAtlasW) {
                cur_x = kPad;
                cur_y += row_h + kPad;
                row_h = 0;
            }
            if (cur_y + spec.cell_h + kPad > 920u) {
                LOGE("touch: SVG atlas overflow at %s/%s", kSkinDirs[s], spec.file);
                break;
            }

            const uint8_t* src = bmp.data();
            const uint32_t src_stride = bmp.stride();
            for (uint32_t y = 0; y < spec.cell_h; ++y) {
                uint8_t* dst = &rgba[(size_t(cur_y + y) * kAtlasW + cur_x) * 4u];
                std::memcpy(dst, src + size_t(y) * src_stride, size_t(spec.cell_w) * 4u);
            }

            g_atlas_uv[s][i] = AtlasUv{
                float(cur_x) / float(kAtlasW),
                float(cur_y) / float(kAtlasH),
                float(cur_x + spec.cell_w) / float(kAtlasW),
                float(cur_y + spec.cell_h) / float(kAtlasH),
                true,
            };
            cur_x += spec.cell_w + kPad;
            row_h = std::max(row_h, spec.cell_h);
            ++loaded_count;
        }
    }

    // Bake compact MC3-style yellow downward racer arrow for online players (no username text)
    g_online_player_arrow_uv = AtlasUv{};
    {
        static constexpr const char kYellowRacerArrowSvg[] =
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'>"
            "<polygon points='8,10 56,10 32,56' fill='#141414' fill-opacity='0.92'/>"
            "<polygon points='13,13 51,13 32,50' fill='#FFD829'/>"
            "<polygon points='17,15 47,15 32,33' fill='#FFF078'/>"
            "<polygon points='32,33 47,15 32,50' fill='#E8A800'/>"
            "</svg>";
        constexpr uint32_t kArrowCell = 64u;
        auto doc = lunasvg::Document::loadFromData(kYellowRacerArrowSvg, sizeof(kYellowRacerArrowSvg) - 1u);
        if (doc) {
            auto bmp = doc->renderToBitmap(kArrowCell, kArrowCell, 0x00000000u);
            if (bmp.valid()) {
                bmp.convertToRGBA();
                if (cur_x + kArrowCell + kPad > kAtlasW) {
                    cur_x = kPad;
                    cur_y += row_h + kPad;
                    row_h = 0;
                }
                if (cur_y + kArrowCell + kPad <= 920u) {
                    const uint8_t* src = bmp.data();
                    const uint32_t src_stride = bmp.stride();
                    for (uint32_t y = 0; y < kArrowCell; ++y) {
                        uint8_t* dst = &rgba[(size_t(cur_y + y) * kAtlasW + cur_x) * 4u];
                        std::memcpy(dst, src + size_t(y) * src_stride, size_t(kArrowCell) * 4u);
                    }
                    g_online_player_arrow_uv = AtlasUv{
                        float(cur_x) / float(kAtlasW),
                        float(cur_y) / float(kAtlasH),
                        float(cur_x + kArrowCell) / float(kAtlasW),
                        float(cur_y + kArrowCell) / float(kAtlasH),
                        true,
                    };
                    cur_x += kArrowCell + kPad;
                    row_h = std::max(row_h, kArrowCell);
                }
            }
        }
    }

    // Bake anti-aliased proportional Google Roboto font into bottom region (y = 928..1500)
    BakeRobotoIntoAtlas(rgba, kAtlasW, kAtlasH, 928u);

    out_w = kAtlasW;
    out_h = kAtlasH;
    LOGI("[OK] touch: rasterized %d outline SVG icons + Roboto font into %ux%u native Vulkan atlas",
         loaded_count, out_w, out_h);
    return loaded_count > 0;
}

void SetSkinReady(bool ready) {
    g_skin_ready.store(ready, std::memory_order_relaxed);
}

// ============================================================================
// Options API (src/common/menu.cpp Touchscreen Options)
// ============================================================================
namespace {
uint32_t Percent(float f) { return uint32_t(std::lround(f * 100.0f)); }
}  // namespace

const char* LayoutName() { return "DEFAULT"; }
void StepLayout(int) {}

uint32_t ControlsOpacity() {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    return Percent(g_opacity);
}

void StepOpacity(int step) {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    g_opacity = float(std::clamp(int(Percent(g_opacity)) + step * 5, 10, 100)) / 100.0f;
    SaveLayout();
}

uint32_t ControlsSize() {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    return Percent(g_scale);
}

void StepSize(int step) {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    g_scale = float(std::clamp(int(Percent(g_scale)) + step * 5, 50, 150)) / 100.0f;
    SaveLayout();
}

const char* SkinName() { return "Outline"; }
void StepSkin(int) {}

const char* StickModeName() {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    return g_analog_stick ? "Analog" : "Buttons";
}

void StepStickMode(int) {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    g_analog_stick = !g_analog_stick;
    g_stick_raw_x = g_stick_raw_y = g_stick_x = g_stick_y = 0.0f;
    SaveLayout();
}

void EditLayout() {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    g_fingers.clear();
    Recount();
    OpenEditor();
}

void ResetLayout() {
    std::lock_guard lock(g_lock);
    EnsureLayout();
    g_layout = ComputeDefaultLayout(Width(), Height());
    g_opacity = kDefaultOpacity;
    g_auto_gas_dist = kDefaultAutoGasDist;
    ClearAutoGasLocked();
    g_scale = 1.0f;
    g_controls_hidden = false;
    SaveLayout();
}

void ResetHints() {
    std::lock_guard lock(g_lock);
    g_tut_active = TutKind::None;
    g_tut_visual = TutKind::None;
    g_tut_dim = 0.0f;
    g_garage_hint_alpha = 0.0f;
    g_city_hint_alpha = 0.0f;
    g_city_hint_start_ms = 0;
    g_bike_hint_alpha = 0.0f;
    g_bike_hint_start_ms = 0;
    g_bike_hint_combo_ms = 0;
    g_tut_cooldown_until = 0;
    g_tut_fire_pulse_until = 0;
    game::Telemetry().tutorial_time_scale.store(1.0f, std::memory_order_relaxed);
    LOGI("[OK] touch: reset all first-time hints");
}

void AddLook(float dx, float dy) {
    static float rx = 0, ry = 0;
    rx += dx;
    ry += dy;
    int ix = int(rx), iy = int(ry);
    rx -= float(ix);
    ry -= float(iy);
    input::g_dx += ix;
    input::g_dy += iy;
}

void PadUsed() {
    input::g_touch = false;
    std::lock_guard lock(g_lock);
    StartFadeLocked(0.0f, NowMs());  // Smooth 200ms fade-out when external controller pressed!
}

bool LookActive() { return !g_editing && !g_advanced_open.load(std::memory_order_relaxed) && input::Active() && input::Play() && !IsMenuLike(CurrentUiContext()); }

bool Firing() {
    std::lock_guard lock(g_lock);
    for (size_t i = 0; i < kButtonCount; i++) {
        if (g_pressed[i] && kButtons[i].press == kAnalogRT) return true;
    }
    return false;
}

void Pump() {
    SDL_Window* window = host::Window();
    bool capture = input::g_keyboard && !input::g_touch && LookActive();
    if (window && capture != SDL_GetWindowRelativeMouseMode(window)) SDL_SetWindowRelativeMouseMode(window, capture);
    // MC3D uses its own built-in Flash keyboard; never pop the Android soft keyboard,
    // which steals window focus and breaks external gamepad input.
    if (window && SDL_TextInputActive(window)) {
        SDL_StopTextInput(window);
    }
    input::g_text_shown = false;
}

}  // namespace touch

namespace host {

void OpenAdvancedOptions() {
    std::lock_guard lock(touch::g_lock);
    touch::g_fingers.clear();
    touch::g_adv_tab = 0;
    touch::g_adv_pressed = -1;
    touch::g_adv_deferred_action = touch::AdvAction::None;
    touch::g_adv_focus = 2;
    touch::g_adv_opened_ms = touch::NowMs();
    touch::g_adv_prev_pad_buttons = 0xFFFFu;
    touch::g_adv_prev_pad_a = true;
    touch::g_adv_prev_pad_b = true;
    touch::g_adv_prev_stick_up = false;
    touch::g_adv_prev_stick_down = false;
    touch::g_advanced_open.store(true, std::memory_order_relaxed);
    vkdrv::LogDriver("[UI] Opened Advanced Options Vulkan overlay");
}

void CloseAdvancedOptions() {
    std::lock_guard lock(touch::g_lock);
    touch::g_advanced_open.store(false, std::memory_order_relaxed);
    touch::g_adv_pressed = -1;
    touch::g_adv_deferred_action = touch::AdvAction::None;
    touch::g_fingers.clear();
}

bool IsAdvancedOptionsOpen() {
    return touch::g_advanced_open.load(std::memory_order_relaxed);
}

}  // namespace host

namespace input {

bool CursorShown() { return false; }
bool Cursor(float&, float&, bool&) { return false; }

bool LeftButton() {
    if (!Active() || g_settle || touch::g_advanced_open.load(std::memory_order_relaxed)) return false;
    if (Down(VK_LBUTTON)) return true;
    std::lock_guard lock(touch::g_lock);
    return std::any_of(touch::g_fingers.begin(), touch::g_fingers.end(), [](const touch::Finger& f) {
        return f.role == touch::Role::None;
    });
}

bool TouchActive() { return g_touch; }

std::string TouchName(int button) {
    std::lock_guard lock(touch::g_lock);
    for (size_t i = 0; i < touch::kButtonCount; i++) {
        const touch::Button& b = touch::kButtons[i];
        if (b.press != button || touch::g_layout[i].hidden) continue;
        return b.label;
    }
    return {};
}

}  // namespace input
