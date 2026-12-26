#pragma once

#include <string>

#include "core/log.h"

namespace game::mods {

// The installed directory identifies the log even after the Lua VM reloads.
void WriteModLog(const std::string& dir, logx::Level level, const std::string& message);

}  // namespace game::mods
