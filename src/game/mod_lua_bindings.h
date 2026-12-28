#pragma once

#include <cstdint>

struct X86Context;
struct lua_State;

namespace game::mods::lua {

extern thread_local X86Context* tl_guest_ctx;
extern thread_local uint8_t* tl_guest_base;

void RegisterCarFunctions(lua_State* L);
void RegisterUiFunctions(lua_State* L);
void RegisterMemoryFunctions(lua_State* L);
void RegisterRadioFunctions(lua_State* L, const char* mod_dir);

}  // namespace game::mods::lua
