---@meta
--- MC3D Remix Android — Lua 5.4 Modding SDK Type Definitions (LuaLS / VS Code)
--- Place this folder in your workspace or reference it in .luarc.json for autocomplete.

---@class mc3.Vec3
---@field x number
---@field y number
---@field z number

---@class mc3.mod
mc3.mod = {}

--- Returns the display name (`mod_name`) from mod_data.json.
---@return string
function mc3.mod.name() end

--- Returns the mod folder name inside mc3dr/mods/.
---@return string
function mc3.mod.folder() end

--- Returns the absolute directory path of this mod on device storage.
---@return string
function mc3.mod.dir() end

--- Returns the version string from mod_data.json.
---@return string
function mc3.mod.version() end

--- Returns the author string from mod_data.json.
---@return string
function mc3.mod.author() end

--- Safely reads a file inside this mod's own folder (max 512 KiB).
--- Path traversal (`..`, absolute paths) is blocked.
---@param rel_path string Relative path inside the mod folder.
---@return string|nil content File bytes as string, or nil on error.
---@return string|nil err Error message when nil is returned.
function mc3.mod.read_file(rel_path) end

---@class mc3.menu
mc3.menu = {}

--- Dynamically adds a button to the Main Menu right after "Advanced Options".
--- Limit: 4 buttons per mod, 16 buttons total across all enabled mods.
---@param label string Text displayed on the Main Menu button.
---@param callback fun() Lua function executed when the player presses the button.
---@return boolean registered True when the button was registered.
function mc3.menu.add_button(label, callback) end

---@class mc3.ui
mc3.ui = {}

--- Shows a native Android alert dialog from Lua.
---@param title string Dialog title.
---@param message? string Dialog body message.
function mc3.ui.dialog(title, message) end

--- Shows a short toast notification from Lua.
---@param message string Toast text.
function mc3.ui.toast(message) end

---@class mc3.car
mc3.car = {}

--- Returns the player car world position {x, y, z}, or nil if not driving.
---@return mc3.Vec3|nil
function mc3.car.get_player_pos() end

--- Returns the player car special meter fill (0.0..1.0), or nil if unavailable.
---@return number|nil
function mc3.car.get_special_fill() end

--- Sets the player car special meter fill (clamped 0.0..1.0).
---@param value number Target fill ratio (0.0..1.0).
---@return boolean applied True when written successfully.
function mc3.car.set_special_fill(value) end

--- Refills player car NOS to equipped capacity.
---@return boolean applied True when refilled.
function mc3.car.refill_nos() end

--- Multiplies special meter recharge speed (clamped 0.1..5.0).
---@param mult number
function mc3.car.set_special_recharge_mult(mult) end

--- Multiplies AI difficulty speed ratio (clamped 0.1..4.0).
---@param mult number
function mc3.car.set_ai_ratio_mult(mult) end

--- Multiplies AI rubberbanding strength (clamped 0.0..3.0).
---@param mult number
function mc3.car.set_rubberband_mult(mult) end

---@class mc3.mem
mc3.mem = {}

--- Reads an unsigned 8-bit integer from committed Xbox guest memory.
---@param va integer Virtual address.
---@return integer|nil
function mc3.mem.read_u8(va) end

--- Reads an unsigned 32-bit integer from committed Xbox guest memory.
---@param va integer Virtual address.
---@return integer|nil
function mc3.mem.read_u32(va) end

--- Reads a 32-bit float from committed Xbox guest memory.
---@param va integer Virtual address.
---@return number|nil
function mc3.mem.read_f32(va) end

--- Writes an unsigned 8-bit integer to committed Xbox guest memory.
---@param va integer Virtual address.
---@param val integer Value (0..255).
---@return boolean ok
function mc3.mem.write_u8(va, val) end

--- Writes an unsigned 32-bit integer to committed Xbox guest memory.
---@param va integer Virtual address.
---@param val integer 32-bit value.
---@return boolean ok
function mc3.mem.write_u32(va, val) end

--- Writes a finite 32-bit float to committed Xbox guest memory.
---@param va integer Virtual address.
---@param val number Float value.
---@return boolean ok
function mc3.mem.write_f32(va, val) end

---@alias mc3.EventName
---| '"init"'
---| '"main_menu"'
---| '"tick"'
---| '"race_start"'

---@class mc3
---@field version string SDK version string (e.g. "1.0").
mc3 = {}

--- Logs an informational message tagged with the mod's folder name.
---@param ... any
function mc3.log(...) end

--- Logs a warning message tagged with the mod's folder name.
---@param ... any
function mc3.warn(...) end

--- Logs an error message tagged with the mod's folder name.
---@param ... any
function mc3.error(...) end

--- Registers a callback for a game/SDK lifecycle event.
---@param event mc3.EventName Event name ("init", "main_menu", "tick", "race_start").
---@param callback fun() Handler function.
function mc3.on(event, callback) end
