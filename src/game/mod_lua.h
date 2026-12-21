#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "game/mod_sdk.h"

struct X86Context;

namespace game::mods::lua {

class ScopedGuestTickCtx {
public:
    ScopedGuestTickCtx(X86Context* ctx, uint8_t* base);
    ~ScopedGuestTickCtx();
    ScopedGuestTickCtx(const ScopedGuestTickCtx&) = delete;
    ScopedGuestTickCtx& operator=(const ScopedGuestTickCtx&) = delete;
private:
    X86Context* prev_ctx_ = nullptr;
    uint8_t* prev_base_ = nullptr;
};

struct ScriptButtonMeta {
    std::string mod_folder;
    std::string mod_name;
    std::string label;
};

// Shuts down any previous Lua VM and creates a clean sandboxed Lua 5.4.7 VM,
// executing each enabled mod's entry script (default: main.lua) with the mc3 SDK API.
void LoadAll(std::vector<ModInfo>& mods);
void Shutdown();

// Dynamic Main Menu buttons registered by Lua scripts via mc3.menu.add_button(label, fn).
std::vector<ScriptButtonMeta> GetButtons();
void TriggerButton(size_t index);

// Event dispatch to Lua callbacks registered via mc3.on(event, fn).
bool HasListeners(const char* event_name);
void FireEvent(const char* event_name);

}  // namespace game::mods::lua
