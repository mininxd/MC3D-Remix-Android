package io.github.mininxd.mc3dr.web

data class DocSection(
    val id: String,
    val shortTitle: String,
    val title: String,
    val summary: String,
    val keywords: List<String>,
)

data class CheatEntry(
    val code: String,
    val aliases: List<String> = emptyList(),
    val category: String, // "port" | "native"
    val effect: String,
    val arcadeTooltip: String? = null,
)

data class ControlBindingRow(
    val control: String,
    val action: String,
    val notes: String? = null,
)

data class TroubleshootingItem(
    val id: String,
    val question: String,
    val answer: String,
)

data class StackLayerRow(
    val layer: String,
    val tech: String,
    val role: String,
)

data class SdkApiMethod(
    val name: String,
    val signature: String,
    val returns: String,
    val category: String, // "core" | "mod" | "ui" | "car" | "world" | "mem"
    val description: String,
)

data class SdkCliCommand(
    val cmd: String,
    val note: String,
)

object WebData {
    const val GAME_DATA_PATH = "/storage/emulated/0/mc3dr/"
    const val REPO_URL = "https://github.com/mininxd/MC3D-Remix-Android"
    const val RELEASES_URL = "https://github.com/mininxd/MC3D-Remix-Android/releases"

    val DOC_SECTIONS = listOf(
        DocSection(
            id = "overview",
            shortTitle = "Device & Setup",
            title = "MC3D Remix Overview",
            summary = "Device specifications, quick launch setup, game data path, and release links.",
            keywords = listOf("overview", "home", "android 10", "arm64", "vulkan", "specs", "quick setup", "apk"),
        ),
        DocSection(
            id = "install",
            shortTitle = "Install",
            title = "Installation & ISO Setup",
            summary = "Requirements, first-launch Download Data or Import .ISO, and Verify Files.",
            keywords = listOf("apk", "sdcard", "mc3dr", "iso", "xiso", "xbe", "download data", "import iso", "verify files", "storage", "android 10", "arm64", "vulkan"),
        ),
        DocSection(
            id = "multiplayer",
            shortTitle = "Online MP",
            title = "Online Career Cruise",
            summary = "Green optional race rooms, flare hosting, starting grid sync, and Server Status.",
            keywords = listOf("multiplayer", "online", "room", "host", "green circle", "flare", "headlights", "countdown", "waiting for players", "server status", "user id"),
        ),
        DocSection(
            id = "controls",
            shortTitle = "Controls",
            title = "Controls & Quick Chat",
            summary = "Touchscreen driving HUD, Xbox/Bluetooth bindings, and Right Stick radial chat.",
            keywords = listOf("controls", "touch", "touchscreen", "gamepad", "controller", "xbox", "steer", "gas", "brake", "handbrake", "burnout", "nitro", "special", "weight transfer", "headlights", "quick chat", "right stick", "hydraulics", "deadzone", "layout"),
        ),
        DocSection(
            id = "audio-graphics",
            shortTitle = "Display & Audio",
            title = "Graphics, Audio & Performance",
            summary = "Render Scale, Vulkan 1.1 visuals, OpenSL ES / AAudio selector, and Display Logs.",
            keywords = listOf("audio", "opensl es", "aaudio", "stutter", "vulkan", "render scale", "reflections", "bumpers", "lod", "debug", "logs"),
        ),
        DocSection(
            id = "cheats",
            shortTitle = "Cheats",
            title = "Cheat Codes & Fair Play",
            summary = "20 cheat codes, Arcade mode in multiplayer, and PublicCheat room locking.",
            keywords = listOf("cheats", "arcade", "zone", "roar", "agro", "specials", "custom room", "fair play", "zerocost", "ghosttown", "fullthrottle"),
        ),
        DocSection(
            id = "modding-sdk",
            shortTitle = "Modding SDK",
            title = "Developer Modding SDK",
            summary = "Lua 5.4 / TypeScript mods, .obj to .mesh converter, and full mc3.* API reference.",
            keywords = listOf("modsdk", "mod", "sdk", "lua", "typescript", "tstl", "mc3", "mc3dr", "metadata.json", "override", "mesh", "obj", "convert-obj", "load_mesh", "spawn_mesh", "snap_ground", "set_bike_nos_bonus", "add_button", "save_data", "load_data", "mem", "read_u32"),
        ),
        DocSection(
            id = "build",
            shortTitle = "Architecture",
            title = "System & Build Architecture",
            summary = "Static XDK 5849 recompilation partitions, repository tree, and Gradle APK build.",
            keywords = listOf("architecture", "gradle", "build", "cmake", "xdk 5849", "recomp", "sdl3", "server", "rust"),
        ),
        DocSection(
            id = "troubleshooting",
            shortTitle = "Fixes",
            title = "Troubleshooting & FAQ",
            summary = "Storage permissions, audio stuttering, controller mapping, and multiplayer room help.",
            keywords = listOf("troubleshoot", "fix", "error", "missing", "stuttering", "crash", "cannot join", "controller"),
        ),
        DocSection(
            id = "about",
            shortTitle = "About",
            title = "About MC3D Remix Android",
            summary = "Engine stack overview, engineering milestones, repository links, and legal notice.",
            keywords = listOf("about", "legal", "engine", "stack", "milestones", "github", "releases", "license"),
        ),
    )

    val CHEAT_LIST = listOf(
        CheatEntry("AMSSRBLHGSHARK", category = "port", effect = "Adds $5,000 cash to your Career bankroll."),
        CheatEntry("FULLTHROTTLE", category = "port", effect = "Automatically regenerates Nitrous (NOS) once depleted."),
        CheatEntry("SECRETDEALER", category = "port", effect = "Unlocks locked REMIX (Special Edition) cars for purchase in the Showroom."),
        CheatEntry("GHOSTTOWN", aliases = listOf("GENOSIDA"), category = "port", effect = "Removes city traffic."),
        CheatEntry("ZEROCOST", category = "port", effect = "Makes vehicles, parts, and upgrades free in the Garage and Showroom."),
        CheatEntry(
            "ARCADE",
            category = "port",
            effect = "Enables Arcade power-up pickups in normal Career races.",
            arcadeTooltip = "When enabled by the room host, Arcade power-ups activate for all racers in multiplayer races and a gold Arcade Mode line appears on the room flare.",
        ),
        CheatEntry("DELIVERY", category = "port", effect = "Unlocks all cities in Career mode."),
        CheatEntry("ONTHEROAD", category = "native", effect = "Disables vehicle damage."),
        CheatEntry("HYPERAGRO", category = "native", effect = "Increases Agro special impact force and physics aggression."),
        CheatEntry("ALLIN", category = "native", effect = "Forces Zone special ability on any vehicle."),
        CheatEntry("DFENS", category = "native", effect = "Forces Agro special ability on any vehicle."),
        CheatEntry("RJNR", category = "native", effect = "Forces Roar special ability on any vehicle."),
        CheatEntry("ROADTRIP", aliases = listOf("CROSSCOUNTRY", "URBANSPRAWL"), category = "native", effect = "Unlocks all cities in Arcade mode."),
        CheatEntry("KUBMIR", category = "native", effect = "Adds $1 to Career cash."),
        CheatEntry("RIMBUK", category = "native", effect = "Subtracts $1 from Career cash."),
        CheatEntry("TRYTHISATHOME", category = "native", effect = "Equips the Flaming Skull driver head."),
        CheatEntry("GETHEADJ", aliases = listOf("GETHEAD0"), category = "native", effect = "Equips the Smiley driver head."),
        CheatEntry("GETHEADK", aliases = listOf("GETHEAD1"), category = "native", effect = "Equips the Pumpkin driver head."),
        CheatEntry("GETHEADL", aliases = listOf("GETHEAD2"), category = "native", effect = "Equips the Bunny driver head."),
        CheatEntry("GETHEADM", aliases = listOf("GETHEAD3"), category = "native", effect = "Equips the Snowman driver head."),
    )

    val TOUCH_DRIVING_CONTROLS = listOf(
        ControlBindingRow("Steer Left / Right (or Stick)", "Steer vehicle / Bike lean", "Switch between buttons and virtual stick anytime via Steer Mode."),
        ControlBindingRow("Gas Pedal", "Accelerate", "Supports Lock Gas for long highway runs."),
        ControlBindingRow("Brake Pedal", "Brake / Reverse", "Hold Brake for 200ms to cancel Lock Gas."),
        ControlBindingRow("Handbrake", "Powerslide / Drift", "Tap before tight corners to kick the rear out."),
        ControlBindingRow("Weight Transfer", "Two-wheel drive / Tight cornering", "Available on cars; Auto Weight Transfer is Off by default."),
        ControlBindingRow("Burnout", "Launch burnout", "Applies Gas + Handbrake together for clean starts and spinouts."),
        ControlBindingRow("Nitro / Turbo", "Fire NOS or Slipstream Turbo", "Appears when your vehicle has Nitrous or a filled Slipstream bar."),
        ControlBindingRow("Special", "Activate Zone / Agro / Roar", "Appears when Special gauge is ready (auto-hidden if disabled in MP)."),
        ControlBindingRow("Hydraulics", "Bounce / Air ride", "Appears automatically on vehicles equipped with hydraulics."),
        ControlBindingRow("Flash", "Flash Headlights", "Accept Career races, or tap/hold to create, join, and start online rooms."),
        ControlBindingRow("Camera / Look Back", "Switch view / Rear mirror", "Cycle bumper, hood, and chase cameras or glance behind."),
        ControlBindingRow("Map / Pause", "City Map / Pause Menu", "Open full city overview or adjust in-game settings."),
        ControlBindingRow("Quick Chat", "Open 8-preset online chat picker", "Appears in Online mode; messages render at top-right HUD."),
    )

    val TOUCH_CONTEXT_CONTROLS = listOf(
        ControlBindingRow("Menus & Garage", "D-Pad + wide OK / Back buttons", "Driving pedals hide automatically outside gameplay."),
        ControlBindingRow("City Map", "Prev City / Next City", "Switch between unlocked cities directly from the map view."),
        ControlBindingRow("Garage Custom Color", "Brightness - / +", "Fine-tune paint lightness when mixing custom colors."),
        ControlBindingRow("Top-Right Utility", "Steer Mode & Layout Settings", "Swap steering style or drag and resize any touch button live."),
    )

    val GAMEPAD_CONTROLS = listOf(
        ControlBindingRow("Left Stick", "Steer vehicle / Bike lean"),
        ControlBindingRow("A", "Gas / Accelerate", "Also confirms selections in menus."),
        ControlBindingRow("X", "Brake / Reverse"),
        ControlBindingRow("RB", "Handbrake (Powerslide / Drift)"),
        ControlBindingRow("LB", "Weight Transfer (Two-wheel drive / Tight cornering)"),
        ControlBindingRow("RT", "Nitrous (NOS) / Slipstream Turbo"),
        ControlBindingRow("LT", "Look Back"),
        ControlBindingRow("Y", "Change Camera View"),
        ControlBindingRow("B", "Flash Headlights", "Accept Career races, back in menus, or tap/hold for online race rooms."),
        ControlBindingRow("L3 (LS Click)", "Activate Special Ability (Zone / Agro / Roar)"),
        ControlBindingRow("D-Pad Down", "Hydraulics (on equipped vehicles)"),
        ControlBindingRow("Back", "Open City Map"),
        ControlBindingRow("Start", "Pause Menu"),
        ControlBindingRow("Right Stick Up / Down", "Native Online Quick Chat (Bank 1/2 & Bank 2/2)", "Rotate RS to pick"),
    )

    val QUICK_CHAT_BANK_1 = listOf(
        "Up" to "Ready to race!",
        "Right" to "Follow me!",
        "Down" to "Wait up!",
        "Left" to "Nice ride!",
    )

    val QUICK_CHAT_BANK_2 = listOf(
        "Up" to "Let's race!",
        "Right" to "Good race!",
        "Down" to "Rematch?",
        "Left" to "Sorry!",
    )

    val SDK_API_CATEGORIES = listOf(
        "all" to "All APIs",
        "core" to "Core & Events",
        "mod" to "Mod & Save",
        "ui" to "Menu & UI",
        "car" to "Vehicles & NOS",
        "world" to "World & .mesh",
        "mem" to "Guest Memory",
    )

    val SDK_API_METHODS = listOf(
        SdkApiMethod("mc3.version", "mc3.version: string", "string", "core", "SDK runtime version string (currently \"1.0\")."),
        SdkApiMethod("mc3.log / warn / error", "mc3.log(...args) | mc3.warn(...args) | mc3.error(...args)", "void", "core", "Writes tagged diagnostics to logcat/Display Logs under the mod folder prefix. Global print() aliases mc3.log()."),
        SdkApiMethod("mc3.on", "mc3.on(\"init\" | \"main_menu\" | \"tick\" | \"race_start\", callback)", "void", "core", "Registers a sandboxed lifecycle hook. Guard tick callbacks with mc3.world.in_gameplay() before probing world geometry."),
        SdkApiMethod("require", "require(modulePath: string)", "any", "core", "Loads helper .lua modules strictly from inside the current mod folder."),
        SdkApiMethod("mc3.mod.name / folder / version / author / dir", "mc3.mod.name() | folder() | version() | author() | dir()", "string", "mod", "Reads metadata.json fields and the resolved Android storage path of the mod folder."),
        SdkApiMethod("mc3.mod.read_file", "mc3.mod.read_file(relPath: string)", "string | nil", "mod", "Reads up to 512 KiB from inside the mod folder. Path traversal (..) and absolute paths are blocked."),
        SdkApiMethod("mc3.mod.save_data / load_data", "mc3.mod.save_data(data: string) | mc3.mod.load_data()", "boolean / string?", "mod", "Persists up to 64 KiB to save.dat inside the mod folder across app restarts."),
        SdkApiMethod("mc3.menu.add_button", "mc3.menu.add_button(label: string, callback: () -> void)", "boolean", "ui", "Inserts a custom button on the native Main Menu right after Options (limit: 4 per mod, 16 total)."),
        SdkApiMethod("mc3.ui.dialog", "mc3.ui.dialog(title: string, message?: string)", "void", "ui", "Displays a native Android alert dialog safely from any Lua hook or menu callback."),
        SdkApiMethod("mc3.ui.toast", "mc3.ui.toast(message: string)", "void", "ui", "Shows a lightweight Android toast message at the bottom of the screen."),
        SdkApiMethod("mc3.ui.banner", "mc3.ui.banner(title, subtitle?, durationSec?, titleArgb?, subArgb?)", "void", "ui", "Draws a centered native MC3 HUD banner directly inside gameplay HUD using MC3's bitmap font."),
        SdkApiMethod("mc3.car.get_player_pos", "mc3.car.get_player_pos()", "{x, y, z} | nil", "car", "Returns active player vehicle world coordinates in meters, or nil outside driving."),
        SdkApiMethod("mc3.car.get_special_fill / set_special_fill", "get_special_fill() | set_special_fill(value: 0..1)", "number? / boolean", "car", "Reads or writes Zone / Agro / Roar special bar fill ratio (clamped 0.0..1.0)."),
        SdkApiMethod("mc3.car.refill_nos", "mc3.car.refill_nos()", "boolean", "car", "Restores active vehicle Nitrous bottles back to equipped capacity."),
        SdkApiMethod("mc3.car.is_bike / get_nos", "mc3.car.is_bike() | mc3.car.get_nos()", "boolean / (cur, max)", "car", "Detects Chopper/Sport Bike class and returns current & maximum Nitro bottle counts."),
        SdkApiMethod("mc3.car.set_bike_nos_bonus", "mc3.car.set_bike_nos_bonus(bonus: 0..10)", "void", "car", "Adds permanent extra Nitro capacity to all player motorcycles while active."),
        SdkApiMethod("mc3.car.set_special_recharge_mult", "mc3.car.set_special_recharge_mult(mult: 0.1..5.0)", "void", "car", "Scales special ability recharge rate across active mods."),
        SdkApiMethod("mc3.car.set_ai_ratio_mult / set_rubberband_mult", "set_ai_ratio_mult(0.1..4.0) | set_rubberband_mult(0.0..3.0)", "void", "car", "Adjusts AI pace multiplier and rubberbanding aggression."),
        SdkApiMethod("mc3.world.city_id / city_name / in_gameplay", "city_id() | city_name() | in_gameplay()", "int? / string / bool", "world", "City IDs: 0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo. in_gameplay() excludes pause, City Map, save, and FMV."),
        SdkApiMethod("mc3.world.load_mesh / load_obj", "mc3.world.load_mesh(relPath: string)", "integer | nil", "world", "Loads native MC3 .mesh (v1.10 ASCII or v2.00/2.1x binary) via mshFile -> modModel/modShader. Passing .obj + .mtl auto-converts to .mesh."),
        SdkApiMethod("mc3.world.spawn_mesh", "spawn_mesh(meshId, x, y, z, scale?, spinRadPerSec?, bobAmp?, cityId?)", "integer | nil", "world", "Spawns an animated native MC3 modModel instance in 3D space. Use cityId = -1 to render in all cities."),
        SdkApiMethod("mc3.world.set_mesh_pos / set_mesh_visible", "set_mesh_pos(id, x, y, z) | set_mesh_visible(id, visible)", "boolean", "world", "Moves or toggles visibility on a spawned 3D instance."),
        SdkApiMethod("mc3.world.remove_mesh / clear_meshes", "remove_mesh(id) | clear_meshes()", "boolean / void", "world", "Removes one spawned instance or clears all active instances and schedules native modModel cleanup."),
        SdkApiMethod("mc3.world.snap_ground", "mc3.world.snap_ground(x, z, topY?, botY?)", "number | nil", "world", "Probes static city road/terrain height between topY (50.0) and botY (-20.0) for flush placement."),
        SdkApiMethod("mc3.world.get_flare_positions", "mc3.world.get_flare_positions()", "{x, y, z}[]", "world", "Returns active race flare anchors in the currently loaded city."),
        SdkApiMethod("mc3.mem.read_u8 / read_u32 / read_f32", "read_u8(va) | read_u32(va) | read_f32(va)", "number | nil", "mem", "Bounds-checked read from committed Xbox virtual address space. Returns nil if unmapped."),
        SdkApiMethod("mc3.mem.write_u8 / write_u32 / write_f32", "write_u8(va, val) | write_u32(va, val) | write_f32(va, val)", "boolean", "mem", "Bounds-checked write to committed Xbox virtual address space (rejects non-finite floats and invalid pages)."),
    )

    val SDK_CLI_COMMANDS = listOf(
        SdkCliCommand("mc3dr init \"My Mod\" --lua -y", "Scaffold metadata.json (default author \"-\"), main.lua (or --ts), and override/"),
        SdkCliCommand("mc3dr convert-obj model.obj -o model.mesh", "Convert Wavefront .obj + .mtl into native MC3 ASCII version: 1.10 .mesh"),
        SdkCliCommand("mc3dr validate \"my mod\"", "Verify metadata.json, script size/syntax, icon.png PNG header, .mesh headers & safe paths"),
        SdkCliCommand("mc3dr build \"my mod\" -o dist/my-mod.zip", "Compile TS (if present), auto-convert .obj -> .mesh, validate & bundle into .zip"),
    )

    val TROUBLESHOOTING_ITEMS = listOf(
        TroubleshootingItem(
            id = "missing-files",
            question = "Game fails to boot or reports missing assets",
            answer = "Confirm that 'All files access' (Manage External Storage) is granted in Android settings. On first launch, choose Download Data or Import .ISO to pick your disc image from anywhere on your phone. From Main Menu > Options, open Verify Files anytime to check and repair missing assets without touching your saved game options.",
        ),
        TroubleshootingItem(
            id = "audio-stutter",
            question = "Audio cracks or stutters on my Android device",
            answer = "Open Options > Audio Options. The Audio Engine selector sits at the very top of the menu. Auto prioritizes the SPSC OpenSL ES engine for low-latency stability, and you can also switch manually between OpenSL ES and AAudio depending on your phone's audio HAL.",
        ),
        TroubleshootingItem(
            id = "public-locked",
            question = "Public room is locked or I cannot see standard room players",
            answer = "If any gameplay-altering cheat is enabled (such as auto-recharge nitro or forced specials), the client locks out the standard Public room to keep races fair and routes cruise sessions into PublicCheat or a custom room name. Turn off gameplay cheats to rejoin Public, or use Arcade Mode (allowed in Public when enabled by the room host).",
        ),
        TroubleshootingItem(
            id = "race-room-start",
            question = "Flash Headlights created a room instead of starting the race immediately",
            answer = "In Online Career Cruise, optional races (red map circles) use multiplayer room staging. Tap Flash Headlights once to create or join the room (the circle and 3D flare turn green), wait for others to join, then hold Flash Headlights as host to start. If you are alone, it launches as a standard single-player race.",
        ),
        TroubleshootingItem(
            id = "specials-disabled",
            question = "Why is my Special gauge hidden during an online race?",
            answer = "To keep multiplayer races balanced, Zone slows down time locally and cannot run fairly in live MP. If any joined racer drives a Zone vehicle (Tuner, Sport Bike, or Exotic) or has Zone forced, all specials and the special HUD gauge are automatically disabled for that race.",
        ),
    )

    val SYSTEM_STACK = listOf(
        StackLayerRow("CPU / Game Code", "XboxXBERecomp (XDK 5849)", "AOT static recompilation of default.xbe into 64 C++ partitions for ARM64-v8a."),
        StackLayerRow("Graphics", "Direct3D 8 -> Vulkan 1.1", "Dedicated render-thread translation with native aspect handling and LOD bumper preservation."),
        StackLayerRow("Audio", "SPSC OpenSL ES / AAudio", "Software DirectSound mixer, ADPCM streams, and reverb with lock-free ring buffer."),
        StackLayerRow("Windowing & Input", "SDL3 + Android Touch", "Physical Xbox / Bluetooth controllers plus customizable touchscreen controls and Quick Chat."),
        StackLayerRow("Modding SDK", "Lua 5.4 + Native modModel", "Sandboxed Lua/TS mods, Android Modloader, and .obj -> MC3 .mesh 3D pipeline."),
        StackLayerRow("Multiplayer", "Custom C++ Client + Rust Relay", "Live Career Cruise sync, green optional race rooms, preview countdown barrier, and Quick Chat."),
    )

    val RECENT_MILESTONES = listOf(
        "Multi-car front and rear bumper preservation (prevents native LOD2 mask_0x24 skip and stale vehPartCull hiding).",
        "Native road-height probe (vehCarSim::PlaceOnRoad) for staggered online race starting grids.",
        "Synchronized pre-race preview barrier with native centered 'Waiting for players (1/2)' HUD indicator before 3-2-1-GO!",
        "Modding SDK v1 with Android Modloader, Lua 5.4 / TypeScript compiler support, and native .mesh 3D rendering via modModel/modShader.",
        "SPSC OpenSL ES / AAudio engine selector at top of Audio Options (replacing Oboe).",
        "Native MC3 red-bar Server Status screen matching Credits layout with tap-to-copy User ID.",
        "Native Verify Files screen inside Main Menu Settings (excluding user game options).",
    )

    const val LUA_3D_SAMPLE = """-- Place collectibles.mesh (or collectibles.obj + .mtl) beside main.lua
local CITY_TOKYO = 3
local mesh_id = mc3.world.load_mesh("collectibles.mesh")
local inst_id = nil

mc3.on("tick", function()
    if not mc3.world.in_gameplay() or mc3.world.city_id() ~= CITY_TOKYO then
        return
    end
    if not inst_id and mesh_id then
        local gy = mc3.world.snap_ground(-185.0, 120.0, 24.0, -20.0) or 1.0
        inst_id = mc3.world.spawn_mesh(mesh_id, -185.0, gy + 1.15, 120.0, 1.15, 2.0, 0.14, CITY_TOKYO)
    end
    local pos = mc3.car.get_player_pos()
    if pos and inst_id then
        local dx, dz = pos.x - (-185.0), pos.z - 120.0
        if (dx * dx + dz * dz) < 12.25 then
            mc3.world.remove_mesh(inst_id)
            inst_id = nil
            mc3.car.set_bike_nos_bonus(1)
            mc3.car.refill_nos()
            mc3.ui.banner("12 / 12 COLLECTIBLES FOUND", "All bikes now has extra nitro", 6.0, 0xFFFFD65A, 0xFF80FF98)
        end
    end
end)"""

    val TS_MOD_SAMPLE = """// Compiled ahead-of-time to Lua 5.4 (main.lua) via `mc3dr build`
let presses = 0;

mc3.on("init", () => {
  mc3.log(`Loaded ${'$'}{mc3.mod.name()} v${'$'}{mc3.mod.version()}`);
});

mc3.menu.add_button("Boost NOS", () => {
  presses += 1;
  if (mc3.car.refill_nos()) {
    mc3.ui.toast(`NOS refilled (${'$'}{presses})`);
  } else {
    mc3.ui.dialog(mc3.mod.name(), "Jump into Free Roam or a race first.");
  }
});"""

    const val MANIFEST_SAMPLE = """{
  "mod_name": "My Awesome Mod",
  "description": "Custom collectibles and gameplay tweaks.",
  "author": "Your Name",
  "version": "1.0.0",
  "entry": "main.lua",
  "load_order": 100
}"""

    const val REPO_TREE = """mc3dr/
  app/             Android application, setup wizard & Modloader
  config/          Recompilation config (game.toml, XDK 5849 symbols)
  generated/game/  64 lifted C++ partitions (x86_recomp.*.cpp)
  native/          Android host, SDL3, Vulkan backend, online client
  src/d3d/         Direct3D 8 to Vulkan 1.1 translator
  src/sound/       DirectSound software mixer & SPSC audio
  src/game/        Gameplay, HUD, race rooms & native mod_world hooks
  modsdk/          Lua 5.4 / TypeScript Modding SDK, CLI & .obj->.mesh tools"""
}
