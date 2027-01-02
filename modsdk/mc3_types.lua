---@meta
--- MC3D Remix Android — Lua 5.4 Modding SDK Type Definitions (LuaLS / VS Code)
--- Place this folder in your workspace or reference it in .luarc.json for autocomplete.

---@class mc3.Vec3
---@field x number
---@field y number
---@field z number

---@class mc3.mod
mc3.mod = {}

--- Returns the display name (`mod_name`) from metadata.json.
---@return string
function mc3.mod.name() end

--- Returns the mod folder name inside mc3dr/mods/.
---@return string
function mc3.mod.folder() end

--- Returns the absolute directory path of this mod on device storage.
---@return string
function mc3.mod.dir() end

--- Returns the version string from metadata.json.
---@return string
function mc3.mod.version() end

--- Returns the author string from metadata.json.
---@return string
function mc3.mod.author() end

--- Safely reads a file inside this mod's own folder (max 512 KiB).
--- Path traversal (`..`, absolute paths) is blocked.
---@param rel_path string Relative path inside the mod folder.
---@return string|nil content File bytes as string, or nil on error.
---@return string|nil err Error message when nil is returned.
function mc3.mod.read_file(rel_path) end

--- Persists string data to save.dat inside this mod's folder (max 64 KiB).
---@param data string
---@return boolean ok
function mc3.mod.save_data(data) end

--- Loads previously saved string data from save.dat inside this mod's folder.
---@return string|nil
function mc3.mod.load_data() end

--- Persists user option overrides (typically JSON) to saves.dat inside this mod's folder (max 64 KiB).
---@param data string
---@return boolean ok
function mc3.mod.save_saves(data) end

--- Loads user option overrides from saves.dat inside this mod's folder.
---@return string|nil
function mc3.mod.load_saves() end

---@class mc3.menu
mc3.menu = {}

--- Dynamically adds a button to the Main Menu after Options.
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

---@alias mc3.TextPosition 'left'|'center'|'right'|'Left'|'Center'|'Right'

--- Show a gameplay HUD line. Send an empty message to clear this position.
---@param message string
---@param position? mc3.TextPosition Defaults to center.
---@param duration_sec? number Seconds, 0.5..15 (default 2).
---@param argb? integer Default 0xFFFFFFFF.
function mc3.ui.text(message, position, duration_sec, argb) end

--- Show a two-line banner using the game’s HUD font.
---@param title string Headline text.
---@param subtitle? string Secondary line below headline.
---@param duration_sec? number Duration in seconds (0.5..15.0, default 4.0).
---@param title_argb? integer ARGB hex color for title (default 0xFFF6C84C).
---@param sub_argb? integer ARGB hex color for subtitle (default 0xFFFFFFFF).
---@param position? mc3.TextPosition Defaults to center.
function mc3.ui.banner(title, subtitle, duration_sec, title_argb, sub_argb, position) end

--- Triggers MC3's authentic hudSplashManager collectible splash (`splash_collectable`, slot 0x1D).
--- Pass `(count, total)` to use the game's localized string, or pass a custom text string.
---@param count_or_text integer|string
---@param total? integer
---@return boolean shown
function mc3.ui.collectible_splash(count_or_text, total) end

---@class mc3.AirState
---@field vehicle_id integer Opaque ID for the current vehicle instance.
---@field airborne boolean True while all wheels are out of contact.
---@field dt number Simulation seconds this tick.
---@field up_y number Vertical component of the vehicle up vector (1 = upright).
---@field rotation_x number Tracked world X rotation since last tick (radians).
---@field rotation_y number Tracked world Y rotation since last tick (radians).
---@field rotation_z number Tracked world Z rotation since last tick (radians).
---@field nitro_active boolean Whether a nitro burst is in progress.
---@field steer number Mapped horizontal steering from left (-1) to right (+1).
---@field lean number Left stick from down (-1) to up (+1).
---@field spin_delta number Signed world yaw since the last sample, in radians.
---@field flip_delta number Signed local pitch since the last sample, in radians.
---@field roll_delta number Signed rotation around the vehicle forward axis since the last sample, in radians.
---@field air_time number Native airborne timer in seconds, zero on contact.
---@field hydraulics_installed boolean Whether the current vehicle has hydraulics installed.
---@field hydraulics_active boolean Whether the current vehicle's hydraulics are active.
---@field has_nos boolean Whether the current vehicle has NOS capacity.
---@field is_bike boolean Whether the current vehicle is a bike.
---@field speed_kmh number Current vehicle speed in km/h.

---@class mc3.car
mc3.car = {}

---@class mc3.Wheel
---@field groups? string Space-separated OBJ group names.
---@field mesh? integer Wheel mesh centered at its axle.
---@field x number Local position in meters.
---@field y number
---@field z number
---@field radius number Rolling radius in meters.
---@field steer? boolean

---@class mc3.NitroFlame
---@field x number Local emitter X position in meters.
---@field y number Local emitter Y position in meters.
---@field z number Local emitter Z position in meters.
---@field dx? number Optional local direction X (defaults to 0).
---@field dy? number Optional local direction Y (defaults to 0).
---@field dz? number Optional local direction Z (defaults to 1, rear-facing).

---@class mc3.AppearanceColor
---@field r number Channel value in 0..1 or 0..255.
---@field g number
---@field b number

---@class mc3.AppearanceOption
---@field category string GTA-style category or a mod-defined category.
---@field id string Stable option identifier.
---@field name? string
---@field price? integer
---@field bottles? integer Minimum bottles for a nitro option, 1..10.
---@field stock? boolean Default when the category has no selection.
---@field material? integer Zero-based body material to override.
---@field material_name? string OBJ material to override.
---@field groups? string Selectable OBJ geometry.
---@field texture? string Relative square BGRA8 file.
---@field color? mc3.AppearanceColor

---@class mc3.AppearanceChoice
---@field category string
---@field id string
---@field name string
---@field price integer
---@field bottles integer
---@field stock boolean
---@field installed boolean

---@class mc3.AppearanceDefinition
---@field nos? boolean
---@field textures? table<string, string> Permanent BGRA8 paths keyed by OBJ material name (SDK 0.1.32).
---@field secondary_name? string
---@field tertiary_name? string
---@field secondary_material? integer
---@field tertiary_material? integer
---@field options? mc3.AppearanceOption[]

---@class mc3.AppearanceState
---@field primary? mc3.AppearanceColor
---@field secondary? mc3.AppearanceColor
---@field tertiary? mc3.AppearanceColor
---@field nos? integer Minimum bottles on offline reset/refill, 0..10.
---@field options? table<string, string>
---@field vinyls? string
---@field livery? string
---@field spoiler? string
---@field hood? string
---@field roof? string
---@field skirt? string
---@field exhaust? string
---@field wheels? string
---@field front_bumper? string
---@field rear_bumper? string
---@field body_kit? string
---@field nitro? string

---@class mc3.Vehicle
---@field id string Unique within the mod folder.
---@field name string Garage label, up to 48 printable ASCII characters.
---@field class 'Tuner'|'Luxury'|'Exotic'|'SUV'|'Muscle'|'Chopper'|'SportBike'
---@field physics? string Stock model key from the same class.
---@field obj? string Original OBJ path within the mod.
---@field axes? string Signed axis order, default x y z.
---@field units? number Meters per source unit.
---@field paint_name? string Body material name in the OBJ.
---@field body_mesh? integer Handle returned by mc3.world.load_mesh.
---@field offset_y? number Vertical offset of the entire car in meters.
---@field wheels? mc3.Wheel[] Up to eight wheel attachments.
---@field rider? mc3.VehicleRider Rider mesh or OBJ group, local position, and optional procedural motion.
---@field details? mc3.VehicleDetail[] Up to sixteen lamps or other state-driven attachments.
---@field nitro_flames? mc3.NitroFlame[] Up to eight custom exhaust/NOS/backfire flame emitters.
---@field bloom? mc3.BloomConfig|boolean Optional per-car bloom override (`power = 0` or `false` disables car bloom).
---@field customization? 'color'|'none'|'appearance'
---@field paint_material? integer Zero-based primary paint material on a native mesh.
---@field appearance? mc3.AppearanceDefinition

---@class mc3.VehicleAttachment
---@field mesh? integer Mesh handle for native-mesh vehicle definitions.
---@field groups? string Space-separated OBJ group/object names for OBJ vehicle definitions.
---@field x? number Local position in meters.
---@field y? number
---@field z? number

---@class mc3.RiderAnimation
---@field lean? number Maximum steering lean in radians, scaled by steering and speed (0..0.75).
---@field turn? number Maximum rider turn toward steering in radians (0..0.75).
---@field tuck? number Forward/down shift at 120 km/h in meters (0..0.5).
---@field brake? number Maximum forward pitch under braking in radians (0..0.75).

---@class mc3.VehicleRider: mc3.VehicleAttachment
---@field animation? mc3.RiderAnimation Procedural rigid-mesh bike-riding motion.

---@class mc3.VehicleDetail: mc3.VehicleAttachment
---@field id string Unique detail identifier, up to 32 ASCII letters, digits, dots, underscores and hyphens.
---@field state? 'always'|'headlights'|'tail_lights'|'brake_lights'|'manual'
---@field emission? number Emissive material intensity from 0 to 4.

---Register a garage vehicle during mod load. The game resolves physics on garage entry.
---@param vehicle mc3.Vehicle
---@return true|nil ok
---@return string|nil error
---@return integer|nil vehicle_id
function mc3.car.register_vehicle(vehicle) end

---@return integer|nil vehicle_id Selected profile car, for this session.
function mc3.car.current_vehicle_id() end

---@class mc3.GarageStatus
---@field id string
---@field name string
---@field class string
---@field vehicle_id integer
---@field status 'pending'|'no_donor'|'full'|'owned'
---@field slot? integer One-based slot, only while owned.
---@field selected boolean
---@field physics? string Assigned donor or requested physics key.

---Read-only snapshot for a vehicle registered by this mod (SDK 0.1.32).
---@param vehicle_id string|integer
---@return mc3.GarageStatus|nil
function mc3.car.get_garage_status(vehicle_id) end

---@class mc3.VehicleComponent
---@field id string Unique component id; reusing an id replaces it.
---@field obj string Standalone OBJ path relative to the mod folder.
---@field units? number Source-unit conversion to meters, default 1.
---@field axes? string Default 'x y z'.
---@field x? number Local meters, -10..10.
---@field y? number Local meters, -10..10.
---@field z? number Local meters, -10..10.
---@field yaw? number Local radians.
---@field pitch? number Local radians.
---@field roll? number Local radians.
---@field scale? number Uniform scale, greater than 0 through 100.
---@field state? 'always'|'headlights'|'tail_lights'|'brake_lights'|'manual'
---@field enabled? boolean Initial manual visibility, default false.
---@field emission? number Emissive intensity, 0..4.
---@field color? mc3.AppearanceColor Independent RGB material override.

---Add or replace a standalone component on this mod's registered vehicle.
---@param vehicle_id string|integer
---@param component mc3.VehicleComponent
---@return boolean success
---@return string|nil error
function mc3.car.set_component(vehicle_id, component) end

---Restore an overridden registration detail when removing its component.
---@param vehicle_id string|integer
---@param component_id string
---@return boolean
function mc3.car.remove_component(vehicle_id, component_id) end

---Sets visibility for a manual detail attached to a vehicle owned by this mod.
---@param vehicle_id string|integer
---@param detail_id string
---@param enabled boolean
---@return boolean
function mc3.car.set_detail(vehicle_id, detail_id, enabled) end

---Moves a vehicle detail attachment relative to the vehicle origin, in meters.
---@param vehicle_id string|integer
---@param detail_id string
---@param x number
---@param y number
---@param z number
---@return boolean
function mc3.car.set_detail_position(vehicle_id, detail_id, x, y, z) end

---Moves the detail with id 'exhaust' relative to the vehicle origin, in meters.
---@param vehicle_id string|integer
---@param x number
---@param y number
---@param z number
---@return boolean
function mc3.car.set_exhaust_position(vehicle_id, x, y, z) end

---Overrides native exhaust/NOS/backfire flame emitters with a single vehicle-local position.
---@param vehicle_id string|integer
---@param x number
---@param y number
---@param z number
---@param dx? number Optional local direction X (default 0).
---@param dy? number Optional local direction Y (default 0).
---@param dz? number Optional local direction Z (default 1, rear-facing).
---@return boolean
function mc3.car.set_nitro_flame_position(vehicle_id, x, y, z, dx, dy, dz) end

---Overrides native exhaust/NOS/backfire flame emitters with 0..8 vehicle-local entries (`{}` disables flames).
---@param vehicle_id string|integer
---@param flames mc3.NitroFlame[]
---@return boolean
function mc3.car.set_nitro_flame_positions(vehicle_id, flames) end

---Restores the physics donor's native exhaust/NOS/backfire flame emitters.
---@param vehicle_id string|integer
---@return boolean
function mc3.car.reset_nitro_flames(vehicle_id) end

---Overrides bloom for one registered vehicle without affecting world bloom.
---Accepts `{ power, threshold, intensity }`, `{ bloom = { power, threshold, intensity } }`,
---`false` (disable), or `nil` (reset). Setting `power = 0` disables bloom for this car.
---@param vehicle_id string|integer
---@param config? mc3.BloomConfig|{ bloom: mc3.BloomConfig }|boolean|nil
---@return boolean ok
function mc3.car.set_bloom(vehicle_id, config) end

---Reads the current bloom override state for one registered vehicle.
---@param vehicle_id string|integer
---@return mc3.BloomState|nil state
function mc3.car.get_bloom(vehicle_id) end

---Clears any bloom override for one registered vehicle.
---@param vehicle_id string|integer
---@return boolean ok
function mc3.car.reset_bloom(vehicle_id) end

---Sets registered-vehicle colors and GTA-style material options and persists them by owner and vehicle ID.
---@param vehicle_id string|integer
---@param appearance mc3.AppearanceState
---@return boolean
function mc3.car.set_appearance(vehicle_id, appearance) end

---Reads the persisted appearance for one registered vehicle.
---@param vehicle_id string|integer
---@return mc3.AppearanceState|nil
function mc3.car.get_appearance(vehicle_id) end

---Catalog in registration order. Installed flags exclude temporary garage previews.
---@param vehicle_id string|integer
---@return mc3.AppearanceChoice[]|nil
function mc3.car.get_appearance_options(vehicle_id) end

---Clears all custom appearance values and selections for one registered vehicle.
---@param vehicle_id string|integer
---@return boolean
function mc3.car.reset_appearance(vehicle_id) end

---@return table|nil state `{headlights, tail_lights, brake_lights}` while driving.
function mc3.car.get_light_state() end


--- Reads the latest mapped Weight Transfer input during tick.
---@return boolean
function mc3.car.weight_transfer_held() end

--- Hold Weight Transfer and steer for a spin or lean for a flip. Call once per offline tick.
---@param scale number Multiplier, clamped to 1..3.
---@param minimum_dps? number Full-stick base rate in degrees per second, 0..720 (default 360).
---@return 'spin'|'flip'|nil mode
function mc3.car.control_air_rotation(scale, minimum_dps) end

--- Hold Weight Transfer and steer for a barrel roll, lean for a flip, or combine both. Call once per offline driving tick.
---@param scale number Multiplier, clamped to 1..3.
---@param minimum_dps? number Full-stick base rate in degrees per second, 0..720 (default 360).
---@return 'roll'|'flip'|'roll+flip'|nil mode
function mc3.car.control_air_tricks(scale, minimum_dps) end

--- SDK 1.5: call every tick to let offline race opponents roll or flip on jumps.
function mc3.car.control_ai_tricks() end

--- Track this airborne tick and scale native rotation while Weight Transfer is held.
---@param scale number Clamped to 1..3.
---@return boolean tracking
function mc3.car.scale_air_rotation(scale) end

--- Attempt one free native nitro burst without changing inventory.
---@return boolean started
function mc3.car.try_reward_boost() end

--- Available during offline driving ticks.
---@return mc3.AirState|nil
function mc3.car.get_air_state() end

--- Adds yaw for this airborne tick only. Clamped to ±1440 degrees per second.
---@param degrees_per_second number
---@return boolean applied
function mc3.car.spin_airborne(degrees_per_second) end

--- Adds bottles during offline driving, raising live capacity as needed up to 10 total.
---@param count integer
---@return integer added
function mc3.car.add_nos(count) end

--- Returns the player car world position {x, y, z}, or nil if not driving.
---@return mc3.Vec3|nil
function mc3.car.get_player_pos() end

--- Resizes the offline player's rendered car. Finite factors clamp to 0.01..100.
---@param x number Width
---@param y number Height
---@param z number Length
---@return boolean accepted
function mc3.car.set_scale(x, y, z) end

--- Current shared player scale. Each axis defaults to 1.
---@return mc3.Vec3
function mc3.car.get_scale() end

--- Restores the original size on all three axes.
function mc3.car.reset_scale() end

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

--- Returns true if the player is driving a motorcycle (Chopper or Sport Bike).
---@return boolean
function mc3.car.is_bike() end

--- Returns current and max nitro bottles (cur, max), or nil if unavailable.
---@return integer|nil cur
---@return integer|nil max
function mc3.car.get_nos() end

--- Grants extra nitro bottle capacity to all player motorcycles & choppers (0..10), even without upgrades.
---@param bonus integer
function mc3.car.set_bike_nos_bonus(bonus) end

---@class mc3.CruiseState: mc3.Vec3
---@field started boolean First tick of this session.
---@field on_foot boolean
---@field traffic boolean Driving a hijacked traffic vehicle.
---@field traffic_id? integer Controlled or parked traffic vehicle.
---@field engine_rev? number Native engine input, 0..1 while driving.
---@field airborne? boolean All wheels off the ground while driving.
---@field zoom number Last camera magnification, default 1.
---@field vehicle_class integer Driven class, or the personal class on foot. -1 if unknown.
---@field personal_class integer Class of the garage vehicle, including its optional override.
---@field bike boolean
---@field profiled boolean Driving with a vehicle profile.
---@field weight_transfer boolean
---@field forward_speed? number Signed m/s while driving.
---@field vehicle_pitch? number Radians, nose up positive.
---@field vehicle_roll? number Radians, right lean positive.
---@field wheelie? boolean
---@field stoppie? boolean
---@field dt number Simulation seconds.
---@field animation_dt number Scaled seconds before the physics cap.
---@field yaw number Radians.
---@field pitch number Radians.
---@field steer number
---@field forward number
---@field turn number Look yaw delta in radians.
---@field tilt number Look pitch delta in radians.
---@field speed number Vehicle speed in km/h.
---@field nearest number Distance to nearest traffic in meters.
---@field contact_speed number Speed of overlapping traffic in m/s.
---@field vehicle_hit? {id:integer,vx:number,vz:number,speed:number} New on-foot impact, horizontal vehicle velocity and speed in m/s.
---@field gas boolean
---@field brake boolean
---@field handbrake boolean
---@field look_back boolean
---@field camera boolean
---@field flash boolean

---@class mc3.EntryPreview: mc3.Vec3
---@field vehicle_x number
---@field vehicle_y number
---@field vehicle_z number
---@field bike boolean
---@field id? integer Traffic vehicle, absent for the personal car.
---@field vehicle_yaw number Vehicle heading in radians.
---@field kind '"personal"'|'"traffic"'
---@field side number -1 for left door, +1 for right door.
---@field yaw number Radians.
---@field distance number Distance to the door approach point in meters.
---@field ready boolean True when close enough to enter.

---@class mc3.EntryTarget: mc3.EntryPreview
---@field token integer Token to pass back to entry_target and enter.

---@class mc3.ExitLanding: mc3.Vec3
---@field side number Signed lateral offset in meters.
---@field forward number Signed forward offset in meters.
---@field yaw number Vehicle heading in radians.
---@field carry boolean Velocity available for move({carry=true}).
---@field vehicle_x number
---@field vehicle_y number
---@field vehicle_z number
---@field vehicle_pitch number
---@field vehicle_roll number

---@class mc3.VehicleProfile
---@field vehicle_class 0|1|2|3|4|5|6|9|10
---@field top number 18..504 km/h.
---@field accel number 0.1..60 m/s².
---@field brake number 0.1..40 m/s².
---@field drag number 0..0.02.
---@field grip number 0.05..3.
---@field loss number 0.05..1.
---@field half_width? number 0.4..2 m.
---@field half_length? number 0.75..5 m.
---@field wheelbase? number 0.75 m to twice half_length.
---@field steering? number Steering lock in degrees, 5..65.
---@field traffic_speed? number Optional NPC speed ceiling, km/h. Zero disables it.

---@class mc3.CruiseOptions
---@field mute_radio? boolean Silence native and custom radio on foot while preserving station timing.

---@class mc3.MoveResult: mc3.Vec3
---@field distance number
---@field airborne boolean
---@field aim_origin mc3.Vec3 Pivot of the forward camera ray after movement.

---@class mc3.TraceResult: mc3.Vec3
---@field distance number
---@field hit boolean
---@field vehicle boolean
---@field target? mc3.TrafficTarget Center of the traffic vehicle hit by this trace.

---@class mc3.TrafficTarget: mc3.Vec3
---@field id integer

---@class mc3.NearbyActor: mc3.TrafficTarget
---@field yaw number
---@field distance number
---@field speed number
---@field vx number
---@field vz number

---@alias mc3.PedestrianTask "native"|"wait"|"talk"|"recover"|"walk"|"flee"|"avoid"|"handsup"|"cower"
---@alias mc3.PedestrianEvent "aim"|"shot"|"blast"|"traffic"|"hijack"
---@class mc3.PedestrianState: mc3.TrafficTarget
---@field yaw number
---@field speed number
---@field vx number
---@field vz number
---@field held boolean
---@field scripted boolean
---@field task mc3.PedestrianTask|"move"
---@field remaining number
---@field look_yaw? number
---@field native_state? integer
---@field native_reaction? integer
---@field event? {kind:mc3.PedestrianEvent,x:number,y:number,z:number}

---@class mc3.Pedestrian: mc3.PedestrianState
---@field distance number
---@field vehicle_hit? {id:integer,vx:number,vz:number,speed:number} ID zero identifies the personal car.

---@class mc3.TrafficCar: mc3.NearbyActor
---@field acceleration number
---@field vehicle_class integer
---@field native_class integer
---@field bike boolean
---@field profiled boolean
---@field stopped boolean
---@field slowing boolean
---@field ai_stopped boolean
---@field crashing boolean
---@field held boolean
---@field controlled boolean
---@field parked boolean
---@field hit_player boolean
---@field wheel_phase number
---@field visual_wheel number
---@field jitter? number
---@field grounded? boolean

---@alias mc3.PadControl "a"|"b"|"x"|"y"|"lb"|"rb"|"lt"|"rt"|"l3"|"r3"|"up"|"down"|"left"|"right"|"select"|"left_stick"|"right_stick"
---@class mc3.ControlAction
---@field id string
---@field pad? mc3.PadControl
---@field native? 'camera'|'city_map' Route a physical button to the native camera or full map.
---@field anchor? "left"|"right"
---@field x? number
---@field y? number
---@field radius? number
---@field icon? integer
---@field nub? integer
---@field drag? boolean
---@field gesture? boolean
---@field continuous? boolean
---@field consume? boolean Suppress only this gamepad button in an overlay.
---@field hold_ms? integer 100..5000 ms. A city_map hold ignores taps and also works in exclusive mode.

---@class mc3.ControlState
---@field dx number
---@field dy number
---@field [string] boolean|number|{x:number,y:number}|{down:boolean,pressed:boolean,dx:number,dy:number}

---@class mc3.controls
mc3.controls = {}

--- Load a 128x128 RGBA8 icon relative to the mod directory.
---@param path string
---@return integer|nil
function mc3.controls.icon(path) end

---@param layout {exclusive?:boolean,actions:mc3.ControlAction[]}
---@return integer|nil
function mc3.controls.define(layout) end

--- Claim a layout for this tick. Omit the handle to release it.
---@param layout? integer
---@return mc3.ControlState|nil
function mc3.controls.use(layout) end

--- Override a touch button for this tick after calling use.
---@param action string
---@param icon integer
---@param arrow? integer
---@param angle? number Clockwise from up in radians.
---@return true|nil
function mc3.controls.indicate(action, icon, arrow, angle) end

---@param action string
---@param hidden? boolean
---@param latched? boolean
---@return {down:boolean,pressed:boolean,released:boolean,dragged:boolean,pad:boolean,dx:number,dy:number}|nil
function mc3.controls.capture(action, hidden, latched) end

---@class mc3.player
mc3.player = {}

--- Claim offline Career Cruise for this tick. Starts on foot.
---@param options? mc3.CruiseOptions
---@return mc3.CruiseState|nil
function mc3.player.cruise(options) end

---@param radius? number Meters, up to 150.
---@param limit? integer 1..128, nearest first.
---@return mc3.TrafficCar[]|nil
function mc3.player.traffic(radius, limit) end

---@param radius? number Meters, up to 150.
---@param limit? integer 1..256, nearest first.
---@return mc3.Pedestrian[]|nil
function mc3.player.pedestrians(radius, limit) end

---@param id integer
---@param seconds number 0 to release, up to 30 to hold.
---@return true|nil
function mc3.player.hold_traffic(id, seconds) end

---@param id integer
---@param seconds number 0 to release, up to 30 to hold.
---@return true|nil
function mc3.player.hold_pedestrian(id, seconds) end

---@param id integer
---@return mc3.PedestrianState|nil
function mc3.player.pedestrian_state(id) end

---@param id integer
---@param task mc3.PedestrianTask
---@param seconds? number
---@param vx? number
---@param vz? number
---@return true|nil
function mc3.player.pedestrian_task(id, task, seconds, vx, vz) end

---@param id integer
---@param x number
---@param z number
---@param seconds number
---@return number|nil
function mc3.player.pedestrian_look_at(id, x, z, seconds) end

---@param id integer
---@param vx number
---@param vz number
---@return true|nil
function mc3.player.pedestrian_move(id, vx, vz) end

---@param id integer
---@return {x:number,y:number,z:number,distance:number}|nil
function mc3.player.pedestrian_path(id) end

---@param id integer
---@param dx number
---@param dz number
---@return boolean|nil
function mc3.player.pedestrian_blocked(id, dx, dz) end

---@param kind mc3.PedestrianEvent
---@param x number
---@param y number
---@param z number
---@param radius number
---@param id? integer
---@return integer|nil
function mc3.player.pedestrian_event(kind, x, y, z, radius, id) end

---@param x number
---@param y number
---@param z number
---@param yaw number
---@return integer|nil
function mc3.player.spawn_pedestrian(x, y, z, yaw) end

---@param id integer
---@return true|nil
function mc3.player.remove_pedestrian(id) end

---@return true|nil
function mc3.player.personal_rider() end

---@param x number
---@param y number
---@param z number
---@return {x:number,y:number,depth:number}|nil
function mc3.player.world_to_screen(x, y, z) end

---@param id integer Zero for the personal vehicle, otherwise a traffic ID.
---@param width number Half-width in meters, 0.4..2.
---@param length number Half-length in meters, 0.75..5.
---@param bike? boolean Use motorcycle mounting clearance.
---@return true|nil
function mc3.player.vehicle_bounds(id, width, length, bike) end

--- Get a copy with one argument. Pass a profile to replace it, or explicit nil to clear it.
---@overload fun(id:integer|"active"):mc3.VehicleProfile|nil
---@param id integer|"active" Zero for personal, traffic ID for a tracked car, or "active" while driving.
---@param profile mc3.VehicleProfile|nil
---@return true|nil
function mc3.player.vehicle_profile(id, profile) end

---@param id integer
---@param model integer
---@param frame? number
---@param yaw? number
---@param offsetY? number
---@param alignGround? boolean
---@param smoothingSeconds? number Pedestrian position or traffic pose smoothing, 0..0.25.
---@param fromFrame? number
---@param blend? number 0 uses fromFrame, 1 uses frame.
---@return boolean|nil ok
---@return {x:number,y:number,z:number,yaw:number}|nil smoothedTrafficPose
function mc3.player.replace_actor(id, model, frame, yaw, offsetY, alignGround, smoothingSeconds, fromFrame, blend) end

---@param id integer Zero for the vehicle being driven, otherwise a traffic ID.
---@param sample integer
---@param gain? number
---@param rate? number
---@param pan? number
---@param one_shot? boolean Renew a separate non-looping voice on vehicle zero.
---@return boolean|nil
function mc3.player.engine_sound(id, sample, gain, rate, pan, one_shot) end

--- Scale spawn targets once per claimed Cruise tick. Omit both arguments to restore.
---@param pedestrians? number 0..1, default 1.
---@param cars? number 0..1, default 1.
---@return boolean|nil pedestriansApplied
---@return boolean|nil carsApplied
function mc3.player.set_population(pedestrians, cars) end

---@param speed number
---@param yaw number
---@param pitch number
---@param cameraDistance? number 0 for first person, or 1..12 meters.
---@param strafe? number Rightward speed in m/s
---@param options? {jump?:boolean,crouch?:boolean,look_back?:boolean,carry?:boolean,jump_speed?:number,gravity?:number,heading?:number,zoom?:number}
---@return mc3.MoveResult|nil
function mc3.player.move(speed, yaw, pitch, cameraDistance, strafe, options) end

--- Inspect the nearest eligible vehicle once per tick without changing the approach.
---@return mc3.EntryPreview|nil
function mc3.player.entry_preview() end

--- Start or refresh an entry approach. Pass the token to keep tracking it.
---@param token? integer
---@param lateral? number Distance from center, 0.49..2.5 m, at least half-width + 0.085.
---@param forward? number Offset along vehicle heading, -2..2 m.
---@return mc3.EntryTarget|nil
function mc3.player.entry_target(token, lateral, forward) end

--- Enter the targeted vehicle when ready, or use the legacy boolean personal/nearest selector.
---@param token? integer|boolean
---@return "personal"|"traffic"|nil
function mc3.player.enter(token) end

---@param options? {bail?:boolean}
---@return true|nil
---@return mc3.ExitLanding|nil
function mc3.player.exit(options) end

--- Apply custom grounded driving handling once per tick.
---@param top number Top speed in km/h (18..504).
---@param accel number Acceleration in m/s^2 (0.1..60).
---@param brake number Braking in m/s^2 (0.1..40).
---@param drag number 0..0.02.
---@param grip number 0.05..3.
---@param loss number 0.05..1.
---@return true|nil
function mc3.player.handling(top, accel, brake, drag, grip, loss) end

--- Probe world ground on foot. Shares the trace budget and keeps the last traffic hit.
---@param x number
---@param y number
---@param z number
---@param above number Nonnegative. Total span up to 30 meters.
---@param below number Nonnegative.
---@return number|nil
function mc3.player.ground_y(x, y, z, above, below) end

---@param yaw number
---@param pitch number
---@param range number
---@param radius? number
---@param originX? number Optional muzzle origin X within 100 m of player.
---@param originY? number Optional muzzle origin Y within 100 m of player.
---@param originZ? number Optional muzzle origin Z within 100 m of player.
---@return mc3.TraceResult|nil
function mc3.player.trace(yaw, pitch, range, radius, originX, originY, originZ) end

---@param seconds number
---@return true|nil
function mc3.player.stop_traffic(seconds) end

--- Stop nearby visible traffic while on foot. Uses the same budget as trace.
---@param x number
---@param y number
---@param z number
---@param radius number Up to 12 meters
---@param seconds number Up to 30 seconds
---@return integer|nil Count stopped, or nil if unavailable
function mc3.player.stop_traffic_near(x, y, z, radius, seconds) end

---@class mc3.actor
mc3.actor = {}

---@param path string
---@return integer|nil
function mc3.actor.load(path) end

---@class mc3.ActorDrawOptions
---@field from_frame? number Previous pose, fractional frames allowed.
---@field blend? number Weight of the new pose, 0..1 (default 1).
---@field pitch? number Radians around local X. Positive tilts forward (-Z) upwards.
---@field roll? number Radians around local forward, positive tips to the right.
---@field pitch_follow? number Attached orientation inherits this fraction of parent pitch, 0..1; default 1.
---@field roll_follow? number Attached orientation inherits this fraction of parent roll, 0..1; default 1.
---@field opacity? number Enable alpha blending with this opacity, 0..1.
---@field additive? boolean Add light using the texture alpha and opacity.
---@field attach? integer Draw relative to an actor replaced by this mod this tick.
---@field tint? integer RGB multiplier, 0x000000..0xffffff.
---@field screen? boolean Viewport fractions from top left. Scale in screen heights. Excludes attach.

---@param id integer
---@param frame number Zero-based, interpolated.
---@param x number
---@param y number
---@param z number
---@param yaw? number
---@param scale? number
---@param options? mc3.ActorDrawOptions
---@return boolean
function mc3.actor.draw(id, frame, x, y, z, yaw, scale, options) end

--- Draw up to 512 camera-facing quads textured with this model in one draw slot.
---@param id integer
---@param yaw number Camera yaw in radians.
---@param pitch number Camera pitch in radians.
---@param additive boolean
---@param values number[] Repeating x, y, z, width, height, rotation (radians), ARGB multiplier.
---@return boolean
function mc3.actor.sprites(id, yaw, pitch, additive, values) end

---@class mc3.sfx
mc3.sfx = {}

---@param path string
---@return integer|nil
function mc3.sfx.load(path) end

---@param id integer
---@param gain? number
---@param channel? integer
---@return boolean
function mc3.sfx.play(id, gain, channel) end

---@class mc3.world
mc3.world = {}

--- Returns the active city ID (0=San Diego, 1=Atlanta, 2=Detroit, 3=Tokyo), or nil.
---@return integer|nil
function mc3.world.city_id() end

--- Returns the active city name ("San Diego", "Atlanta", "Detroit", "Tokyo", or "").
---@return string
function mc3.world.city_name() end

--- Returns true when actively driving in gameplay (not paused, map, save, or FMV).
---@return boolean
function mc3.world.in_gameplay() end

--- Loads a native MC3 .mesh file (or auto-converts Wavefront .obj + .mtl to .mesh) from inside this mod's folder.
---@param rel_path string
---@return integer|nil mesh_id
function mc3.world.load_mesh(rel_path) end

--- Compatibility alias for mc3.world.load_mesh(); auto-converts .obj + .mtl to native .mesh.
---@param rel_path string
---@return integer|nil mesh_id
function mc3.world.load_obj(rel_path) end

--- Spawns a loaded 3D mesh in world space.
---@param mesh_id integer
---@param x number
---@param y number
---@param z number
---@param scale? number
---@param spin_speed? number
---@param bob_amp? number
---@param city_id? integer
---@return integer|nil instance_id
function mc3.world.spawn_mesh(mesh_id, x, y, z, scale, spin_speed, bob_amp, city_id) end

--- Spawns a mesh with independent X, Y, and Z scale values, clamped to 0.01..100.
---@param mesh_id integer
---@param x number
---@param y number
---@param z number
---@param scale_x number
---@param scale_y number
---@param scale_z number
---@param spin_speed? number
---@param bob_amp? number
---@param city_id? integer
---@return integer|nil instance_id
function mc3.world.spawn_mesh_scaled(mesh_id, x, y, z, scale_x, scale_y, scale_z, spin_speed, bob_amp, city_id) end

---@param instance_id integer
---@param x number
---@param y number
---@param z number
---@return boolean
function mc3.world.set_mesh_pos(instance_id, x, y, z) end

--- Changes independent X, Y, and Z scale values for a mesh instance.
---@param instance_id integer
---@param scale_x number
---@param scale_y number
---@param scale_z number
---@return boolean applied
function mc3.world.set_mesh_scale(instance_id, scale_x, scale_y, scale_z) end

---@param instance_id integer
---@param visible boolean
---@return boolean
function mc3.world.set_mesh_visible(instance_id, visible) end

---@param instance_id integer
---@return boolean
function mc3.world.remove_mesh(instance_id) end

function mc3.world.clear_meshes() end

--- Probes static road/ground height at (x, z) inside tick handlers.
---@param x number
---@param z number
---@param top_y? number
---@param bot_y? number
---@return number|nil y
function mc3.world.snap_ground(x, z, top_y, bot_y) end

--- Returns active race flare positions {x, y, z} in the loaded city.
---@return mc3.Vec3[]
function mc3.world.get_flare_positions() end

---@class mc3.BloomConfig
---@field power? number 0 disables bloom completely for this car; default 1.0 (0..4).
---@field threshold? number Brightness cutoff above which this car blooms (0..1, default 0.70).
---@field intensity? number Bloom strength multiplier for this car (0..4, default 1.0).

---@class mc3.BloomState
---@field enabled boolean
---@field active boolean
---@field power number
---@field threshold number
---@field intensity number

--- Spawns MC3's native 500-particle collectible pickup burst at `(x, y, z)`.
---@param x number
---@param y number
---@param z number
---@param ground_y? number
---@return boolean spawned
function mc3.world.spawn_pickup_fx(x, y, z, ground_y) end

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

---@class mc3.RadioFolderOptions
---@field station? string Display station name shown on the HUD banner.
---@field station_name? string Alias of station.
---@field shuffle? boolean Randomize track advance order (default false).
---@field volume? number Station gain from 0 to 1 (default 1), multiplied by Music Volume.
---@field mute_native? boolean Mute MC3 native radio music (default true).
---@field hud_banner? boolean Show HUD Now-Playing banner on track changes (default true).
---@field intercept_controls? boolean Intercept RadioNext / RadioPrev controls (default true).
---@field autoplay? boolean Start playback immediately (default true).
---@field recursive? boolean Scan subfolders recursively (default false).

---@class mc3.RadioState
---@field active boolean
---@field playing boolean
---@field paused boolean
---@field station_name string
---@field folder string
---@field track_title string
---@field track_path string
---@field track_index integer
---@field track_count integer
---@field shuffle boolean
---@field volume number Station gain before Music Volume.
---@field mute_native boolean
---@field hud_banner boolean
---@field intercept_controls boolean
---@field elapsed_sec number
---@field duration_sec number

---@class mc3.RadioTrackInfo
---@field index integer
---@field title string
---@field path string

---@class mc3.radio
mc3.radio = {}

--- Loads all supported audio files (.mp3, .m4a, .aac, .ogg, .opus, .flac, .wav) from a folder.
---@param path string Mod-relative folder or absolute device path.
---@param opts? mc3.RadioFolderOptions
---@return integer|nil count, string|nil err
function mc3.radio.set_folder(path, opts) end

function mc3.radio.clear_tracks() end

---@param path string Mod-relative or absolute audio file path.
---@param title? string Optional display title.
---@return boolean ok, string|nil err
function mc3.radio.add_track(path, title) end

---@param index? integer 1-based track index (optional).
---@return boolean ok
function mc3.radio.play(index) end

function mc3.radio.pause() end
function mc3.radio.resume() end
function mc3.radio.stop() end

---@return boolean ok
function mc3.radio.next() end

---@return boolean ok
function mc3.radio.prev() end

---@param name string
function mc3.radio.set_station_name(name) end

---@param enabled boolean
function mc3.radio.set_shuffle(enabled) end

---@param volume number Station gain from 0 to 1.
function mc3.radio.set_volume(volume) end

---@param enabled boolean
function mc3.radio.set_mute_native(enabled) end

---@param enabled boolean
function mc3.radio.set_hud_banner(enabled) end

---@param enabled boolean
function mc3.radio.set_intercept_controls(enabled) end

---@return mc3.RadioState
function mc3.radio.state() end

---@return mc3.RadioTrackInfo[]
function mc3.radio.tracks() end

---@alias mc3.EventName
---| '"init"'
---| '"main_menu"'
---| '"tick"'
---| '"race_start"'
---| '"radio_track"'

---@class mc3
---@field version string SDK runtime version string.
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
---@param event mc3.EventName Event name ("init", "main_menu", "tick", "race_start", "radio_track").
---@param callback fun() Handler function.
function mc3.on(event, callback) end
