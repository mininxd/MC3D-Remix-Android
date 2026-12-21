import type { AccordionItemData } from "@/components/ui/accordion";

export interface DocSection {
  id: string;
  shortTitle: string;
  title: string;
  summary: string;
  keywords: string[];
}

export const DOC_SECTIONS: DocSection[] = [
  {
    id: "install",
    shortTitle: "Install",
    title: "Installation & Setup",
    summary: "Device requirements, first-launch Download Data or Import .ISO setup, and Verify Files.",
    keywords: ["apk", "sdcard", "mc3dr", "iso", "xiso", "xbe", "download data", "import iso", "verify files", "storage", "android 10", "arm64", "vulkan"],
  },
  {
    id: "controls",
    shortTitle: "Controls",
    title: "Touchscreen & Gamepad Controls",
    summary: "Full driving, menu, camera, Quick Chat, and customization guide for touch and controllers.",
    keywords: ["controls", "touch", "touchscreen", "gamepad", "controller", "xbox", "steer", "gas", "brake", "handbrake", "burnout", "nitro", "special", "weight transfer", "headlights", "quick chat", "right stick", "hydraulics", "deadzone", "layout"],
  },
  {
    id: "multiplayer",
    shortTitle: "Online MP",
    title: "Online Cruise & Race Rooms",
    summary: "Connecting online, cruising cities, hosting green optional race rooms, and Server Status.",
    keywords: ["multiplayer", "online", "room", "host", "green circle", "flare", "headlights", "countdown", "waiting for players", "server status", "user id"],
  },
  {
    id: "cheats",
    shortTitle: "Cheats",
    title: "Cheat Codes & Fair Play",
    summary: "How to enter cheats, Cheat Collection, fair-play multiplayer rules, and all 20 codes.",
    keywords: ["cheats", "arcade", "zone", "roar", "agro", "specials", "custom room", "fair play", "zerocost", "ghosttown", "fullthrottle"],
  },
  {
    id: "audio-graphics",
    shortTitle: "Audio & GPU",
    title: "Graphics, Audio & Performance",
    summary: "Render Scale, Vulkan 1.1 visuals, OpenSL ES / AAudio engine selector, and Display Logs.",
    keywords: ["audio", "opensl es", "aaudio", "stutter", "vulkan", "render scale", "reflections", "bumpers", "lod", "debug", "logs"],
  },
  {
    id: "modding-sdk",
    shortTitle: "Modding SDK",
    title: "Developer Modding SDK & API Reference",
    summary: "Build Lua 5.4 or TypeScript mods, convert .obj to native .mesh, override assets, and use mc3.* APIs.",
    keywords: [
      "modsdk", "mod", "sdk", "lua", "typescript", "tstl", "mc3", "mc3dr", "metadata.json",
      "override", "mesh", "obj", "convert-obj", "load_mesh", "spawn_mesh", "snap_ground",
      "set_bike_nos_bonus", "add_button", "save_data", "load_data", "mem", "read_u32",
    ],
  },
  {
    id: "build",
    shortTitle: "Architecture",
    title: "Project Layout & Building",
    summary: "Static recompilation modules, native Android host architecture, and building from source.",
    keywords: ["architecture", "gradle", "build", "cmake", "xdk 5849", "recomp", "sdl3", "server", "rust"],
  },
  {
    id: "troubleshooting",
    shortTitle: "Fixes",
    title: "Troubleshooting",
    summary: "Answers for setup errors, audio crackling, controller input, and online room issues.",
    keywords: ["troubleshoot", "fix", "error", "missing", "stuttering", "crash", "cannot join", "controller"],
  },
];

export interface CheatEntry {
  code: string;
  aliases?: string[];
  category: "port" | "native";
  effect: string;
  arcadeTooltip?: string;
}

export const CHEAT_LIST: CheatEntry[] = [
  // Custom Android Port Cheats (7)
  {
    code: "AMSSRBLHGSHARK",
    category: "port",
    effect: "Adds $5,000 cash to your Career bankroll.",
  },
  {
    code: "FULLTHROTTLE",
    category: "port",
    effect: "Automatically regenerates Nitrous (NOS) once depleted.",
  },
  {
    code: "SECRETDEALER",
    category: "port",
    effect: "Unlocks locked REMIX (Special Edition) cars for purchase in the Showroom.",
  },
  {
    code: "GHOSTTOWN",
    aliases: ["GENOSIDA"],
    category: "port",
    effect: "Removes city traffic.",
  },
  {
    code: "ZEROCOST",
    category: "port",
    effect: "Makes vehicles, parts, and upgrades free in the Garage and Showroom.",
  },
  {
    code: "ARCADE",
    category: "port",
    effect: "Enables Arcade power-up pickups in normal Career races.",
    arcadeTooltip:
      "When enabled by the room host, Arcade power-ups activate for all racers in multiplayer races and a gold Arcade Mode line appears on the room flare.",
  },
  {
    code: "DELIVERY",
    category: "port",
    effect: "Unlocks all cities in Career mode.",
  },

  // Native MC3: DUB Edition Remix Cheats (13)
  {
    code: "ONTHEROAD",
    category: "native",
    effect: "Disables vehicle damage.",
  },
  {
    code: "HYPERAGRO",
    category: "native",
    effect: "Increases Agro special impact force and physics aggression.",
  },
  {
    code: "ALLIN",
    category: "native",
    effect: "Forces Zone special ability on any vehicle.",
  },
  {
    code: "DFENS",
    category: "native",
    effect: "Forces Agro special ability on any vehicle.",
  },
  {
    code: "RJNR",
    category: "native",
    effect: "Forces Roar special ability on any vehicle.",
  },
  {
    code: "ROADTRIP",
    aliases: ["CROSSCOUNTRY", "URBANSPRAWL"],
    category: "native",
    effect: "Unlocks all cities in Arcade mode.",
  },
  {
    code: "KUBMIR",
    category: "native",
    effect: "Adds $1 to Career cash.",
  },
  {
    code: "RIMBUK",
    category: "native",
    effect: "Subtracts $1 from Career cash.",
  },
  {
    code: "TRYTHISATHOME",
    category: "native",
    effect: "Equips the Flaming Skull driver head.",
  },
  {
    code: "GETHEADJ",
    aliases: ["GETHEAD0"],
    category: "native",
    effect: "Equips the Smiley driver head.",
  },
  {
    code: "GETHEADK",
    aliases: ["GETHEAD1"],
    category: "native",
    effect: "Equips the Pumpkin driver head.",
  },
  {
    code: "GETHEADL",
    aliases: ["GETHEAD2"],
    category: "native",
    effect: "Equips the Bunny driver head.",
  },
  {
    code: "GETHEADM",
    aliases: ["GETHEAD3"],
    category: "native",
    effect: "Equips the Snowman driver head.",
  },
];

export interface ControlBindingRow {
  control: string;
  action: string;
  notes?: string;
}

export const TOUCH_DRIVING_CONTROLS: ControlBindingRow[] = [
  { control: "Steer Left / Right (or Analog Stick)", action: "Steer vehicle / Bike lean", notes: "Switch between buttons and virtual stick anytime via Steer Mode." },
  { control: "Gas Pedal", action: "Accelerate", notes: "Supports Lock Gas for long highway runs." },
  { control: "Brake Pedal", action: "Brake / Reverse", notes: "Hold Brake for 200ms to cancel Lock Gas." },
  { control: "Handbrake", action: "Powerslide / Drift", notes: "Tap before tight corners to kick the rear out." },
  { control: "Weight Transfer", action: "Two-wheel drive / Tight cornering", notes: "Available on cars; Auto Weight Transfer is Off by default." },
  { control: "Burnout", action: "Launch burnout", notes: "Applies Gas + Handbrake together for clean starts and spinouts." },
  { control: "Nitro / Turbo", action: "Fire NOS or Slipstream Turbo", notes: "Appears when your vehicle has Nitrous or a filled Slipstream bar." },
  { control: "Special", action: "Activate Zone / Agro / Roar", notes: "Appears when Special gauge is ready (auto-hidden if disabled in MP)." },
  { control: "Hydraulics", action: "Bounce / Air ride", notes: "Appears automatically on vehicles equipped with hydraulics." },
  { control: "Flash", action: "Flash Headlights", notes: "Accept Career races, or tap/hold to create, join, and start online rooms." },
  { control: "Camera / Look Back", action: "Switch view / Rear mirror", notes: "Cycle bumper, hood, and chase cameras or glance behind." },
  { control: "Map / Pause", action: "City Map / Pause Menu", notes: "Open full city overview or adjust in-game settings." },
  { control: "Quick Chat", action: "Open 8-preset online chat picker", notes: "Appears in Online mode; messages render at top-right HUD." },
];

export const TOUCH_CONTEXT_CONTROLS: ControlBindingRow[] = [
  { control: "Menus & Garage", action: "D-Pad + wide OK / Back buttons", notes: "Driving pedals hide automatically outside gameplay." },
  { control: "City Map", action: "Prev City / Next City", notes: "Switch between unlocked cities directly from the map view." },
  { control: "Garage Custom Color", action: "Brightness - / +", notes: "Fine-tune paint lightness when mixing custom colors." },
  { control: "Top-Right Utility", action: "Steer Mode & Layout Settings", notes: "Swap steering style or drag and resize any touch button live." },
];

export const GAMEPAD_CONTROLS: ControlBindingRow[] = [
  { control: "Left Stick", action: "Steer vehicle / Bike lean" },
  { control: "A", action: "Gas / Accelerate", notes: "Also confirms selections in menus." },
  { control: "X", action: "Brake / Reverse" },
  { control: "RB", action: "Handbrake (Powerslide / Drift)" },
  { control: "LB", action: "Weight Transfer (Two-wheel drive / Tight cornering)" },
  { control: "RT", action: "Nitrous (NOS) / Slipstream Turbo" },
  { control: "LT", action: "Look Back" },
  { control: "Y", action: "Change Camera View" },
  { control: "B", action: "Flash Headlights", notes: "Accept Career races, skip preview / back in menus, or tap/hold for online race rooms." },
  { control: "L3 (LS Click)", action: "Activate Special Ability (Zone / Agro / Roar)" },
  { control: "D-Pad Down", action: "Hydraulics (on equipped vehicles)" },
  { control: "Back", action: "Open City Map" },
  { control: "Start", action: "Pause Menu" },
  { control: "Right Stick Up / Down", action: "Native Online Quick Chat (Bank 1/2 & Bank 2/2)", notes: "Rotate RS to pick" },
];

export const QUICK_CHAT_BANK_1 = [
  { dir: "Up", text: "Ready to race!" },
  { dir: "Right", text: "Follow me!" },
  { dir: "Down", text: "Wait up!" },
  { dir: "Left", text: "Nice ride!" },
];

export const QUICK_CHAT_BANK_2 = [
  { dir: "Up", text: "Let's race!" },
  { dir: "Right", text: "Good race!" },
  { dir: "Down", text: "Rematch?" },
  { dir: "Left", text: "Sorry!" },
];

export const TROUBLESHOOTING_ITEMS: AccordionItemData[] = [
  {
    id: "missing-files",
    question: "Game fails to boot or reports missing assets",
    answer:
      "Confirm that 'All files access' (Manage External Storage) is granted in Android settings. On first launch, choose Download Data or Import .ISO to pick your disc image from anywhere on your phone. From Main Menu > Options, open Verify Files anytime to check and repair missing assets without touching your saved game options.",
  },
  {
    id: "audio-stutter",
    question: "Audio cracks or stutters on my Android device",
    answer:
      "Open Options > Audio Options. The Audio Engine selector sits at the very top of the menu. Auto prioritizes the SPSC OpenSL ES engine for low-latency stability, and you can also switch manually between OpenSL ES and AAudio depending on your phone's audio HAL.",
  },
  {
    id: "public-locked",
    question: "Public room is locked or I cannot see standard room players",
    answer:
      "If any gameplay-altering cheat is enabled (such as auto-recharge nitro or forced specials), the client locks out the standard Public room to keep races fair and routes cruise sessions into PublicCheat or a custom room name. Turn off gameplay cheats to rejoin Public, or use Arcade Mode (which is allowed in Public when enabled by the room host).",
  },
  {
    id: "race-room-start",
    question: "Flash Headlights created a room instead of starting the race immediately",
    answer:
      "In Online Career Cruise, optional races (red map circles) use multiplayer room staging. Tap Flash Headlights once to create or join the room (the circle and 3D flare turn green), wait for others to pull up and tap Flash Headlights to join, then hold Flash Headlights as host to start. If you are alone in the room, the race starts as a standard single-player race so pause remains available.",
  },
  {
    id: "specials-disabled",
    question: "Why is my Special gauge hidden during an online race?",
    answer:
      "To keep multiplayer races balanced, Zone slows down time locally and cannot run fairly in live MP. If any joined racer drives a Zone vehicle (Tuner, Sport Bike, or Exotic) or has Zone forced, all specials and the special HUD gauge are automatically disabled for that race. Roar and Agro remain enabled when no Zone vehicle is in the room.",
  },
];

export const SYSTEM_STACK = [
  { layer: "CPU / Game Code", tech: "XboxXBERecomp (XDK 5849)", role: "AOT static recompilation of default.xbe into 64 C++ partitions for ARM64-v8a." },
  { layer: "Graphics", tech: "Direct3D 8 -> Vulkan 1.1", role: "Dedicated render-thread translation with native aspect handling and LOD bumper preservation." },
  { layer: "Audio", tech: "SPSC OpenSL ES / AAudio", role: "Software DirectSound mixer, ADPCM streams, and reverb with lock-free ring buffer." },
  { layer: "Windowing & Input", tech: "SDL3 + Android Touch", role: "Physical Xbox / Bluetooth controllers plus customizable touchscreen controls and Quick Chat." },
  { layer: "Multiplayer", tech: "Custom C++ Client + Rust Relay", role: "Live Career Cruise sync, green optional race rooms, preview countdown barrier, and Quick Chat." },
];

export const RECENT_MILESTONES = [
  "Multi-car front and rear bumper preservation (prevents native LOD2 mask_0x24 skip and stale vehPartCull hiding).",
  "Native road-height probe (vehCarSim::PlaceOnRoad) for staggered online race starting grids.",
  "Synchronized pre-race preview barrier with native centered 'Waiting for players (1/2)' HUD indicator before 3-2-1-GO!",
  "Native green map circles, green 3D smoke flares, multi-line player list with (host) tag, and gold Arcade Mode banner.",
  "SPSC OpenSL ES / AAudio engine selector at top of Audio Options (replacing Oboe).",
  "Native MC3 red-bar Server Status screen matching Credits layout with tap-to-copy User ID.",
  "Native Verify Files screen inside Main Menu Settings (excluding user game options).",
];

export type SdkApiCategory = "core" | "mod" | "ui" | "car" | "world" | "mem";

export interface SdkApiMethod {
  name: string;
  signature: string;
  returns: string;
  category: SdkApiCategory;
  description: string;
}

export const SDK_API_CATEGORIES: { id: "all" | SdkApiCategory; label: string }[] = [
  { id: "all", label: "All APIs" },
  { id: "core", label: "Core & Events" },
  { id: "mod", label: "Mod & Save" },
  { id: "ui", label: "Menu & UI" },
  { id: "car", label: "Vehicles & NOS" },
  { id: "world", label: "World & .mesh" },
  { id: "mem", label: "Guest Memory" },
];

export const SDK_API_METHODS: SdkApiMethod[] = [
  // Core & Lifecycle
  {
    name: "mc3.version",
    signature: "mc3.version: string",
    returns: "string",
    category: "core",
    description: "SDK runtime version string (currently \"1.0\").",
  },
  {
    name: "mc3.log / warn / error",
    signature: "mc3.log(...args) | mc3.warn(...args) | mc3.error(...args)",
    returns: "void",
    category: "core",
    description: "Writes tagged diagnostics to logcat/Display Logs under the mod folder prefix. Global print() aliases mc3.log().",
  },
  {
    name: "mc3.on",
    signature: "mc3.on(\"init\" | \"main_menu\" | \"tick\" | \"race_start\", callback)",
    returns: "void",
    category: "core",
    description: "Registers a sandboxed lifecycle hook. Guard tick callbacks with mc3.world.in_gameplay() before probing world geometry.",
  },
  {
    name: "require",
    signature: "require(modulePath: string)",
    returns: "any",
    category: "core",
    description: "Loads helper .lua modules strictly from inside the current mod folder.",
  },

  // Mod Metadata, Files & Persistent Data
  {
    name: "mc3.mod.name / folder / version / author / dir",
    signature: "mc3.mod.name() | folder() | version() | author() | dir()",
    returns: "string",
    category: "mod",
    description: "Reads metadata.json fields and the resolved Android storage path of the mod folder.",
  },
  {
    name: "mc3.mod.read_file",
    signature: "mc3.mod.read_file(relPath: string)",
    returns: "string | nil, string | nil",
    category: "mod",
    description: "Reads up to 512 KiB from inside the mod folder. Path traversal (..) and absolute paths are blocked.",
  },
  {
    name: "mc3.mod.save_data / load_data",
    signature: "mc3.mod.save_data(data: string) | mc3.mod.load_data()",
    returns: "boolean / string | nil",
    category: "mod",
    description: "Persists up to 64 KiB to save.dat inside the mod folder across app restarts.",
  },

  // Main Menu & Android UI
  {
    name: "mc3.menu.add_button",
    signature: "mc3.menu.add_button(label: string, callback: () => void)",
    returns: "boolean",
    category: "ui",
    description: "Inserts a custom button on the native Main Menu right after Options (limit: 4 per mod, 16 total).",
  },
  {
    name: "mc3.ui.dialog",
    signature: "mc3.ui.dialog(title: string, message?: string)",
    returns: "void",
    category: "ui",
    description: "Displays a native Android alert dialog safely from any Lua hook or menu callback.",
  },
  {
    name: "mc3.ui.toast",
    signature: "mc3.ui.toast(message: string)",
    returns: "void",
    category: "ui",
    description: "Shows a lightweight Android toast message at the bottom of the screen.",
  },

  // Vehicles, Bikes & Gameplay
  {
    name: "mc3.car.get_player_pos",
    signature: "mc3.car.get_player_pos()",
    returns: "{x, y, z} | nil",
    category: "car",
    description: "Returns the active player vehicle world coordinates in meters, or nil outside driving.",
  },
  {
    name: "mc3.car.get_special_fill / set_special_fill",
    signature: "mc3.car.get_special_fill() | mc3.car.set_special_fill(value: 0..1)",
    returns: "number | nil / boolean",
    category: "car",
    description: "Reads or writes the Zone / Agro / Roar special bar fill ratio (clamped 0.0..1.0).",
  },
  {
    name: "mc3.car.refill_nos",
    signature: "mc3.car.refill_nos()",
    returns: "boolean",
    category: "car",
    description: "Restores active vehicle Nitrous bottles back to equipped capacity.",
  },
  {
    name: "mc3.car.is_bike / get_nos",
    signature: "mc3.car.is_bike() | mc3.car.get_nos()",
    returns: "boolean / (cur, max)",
    category: "car",
    description: "Detects Chopper/Sport Bike class and returns current & maximum Nitro bottle counts.",
  },
  {
    name: "mc3.car.set_bike_nos_bonus",
    signature: "mc3.car.set_bike_nos_bonus(bonus: 0..10)",
    returns: "void",
    category: "car",
    description: "Adds permanent extra Nitro capacity to all player motorcycles while active.",
  },
  {
    name: "mc3.car.set_special_recharge_mult",
    signature: "mc3.car.set_special_recharge_mult(mult: 0.1..5.0)",
    returns: "void",
    category: "car",
    description: "Scales special bar fill speed across active mods.",
  },
  {
    name: "mc3.car.set_ai_ratio_mult / set_rubberband_mult",
    signature: "mc3.car.set_ai_ratio_mult(0.1..4.0) | mc3.car.set_rubberband_mult(0.0..3.0)",
    returns: "void",
    category: "car",
    description: "Adjusts AI pace multiplier and rubberbanding aggression.",
  },

  // Native 3D World Objects (.mesh / .obj)
  {
    name: "mc3.world.city_id / city_name / in_gameplay",
    signature: "city_id() | city_name() | in_gameplay()",
    returns: "integer | nil / string / boolean",
    category: "world",
    description: "City IDs: 0 San Diego, 1 Atlanta, 2 Detroit, 3 Tokyo. in_gameplay() excludes pause, City Map, save, and FMV.",
  },
  {
    name: "mc3.world.load_mesh / load_obj",
    signature: "mc3.world.load_mesh(relPath: string)",
    returns: "integer | nil (mesh_id)",
    category: "world",
    description: "Loads native MC3 .mesh (v1.10 ASCII or v2.00/2.1x binary) via mshFile -> modModel/modShader. Passing .obj + .mtl auto-converts to .mesh.",
  },
  {
    name: "mc3.world.spawn_mesh",
    signature: "spawn_mesh(meshId, x, y, z, scale?, spinRadPerSec?, bobAmp?, cityId?)",
    returns: "integer | nil (instance_id)",
    category: "world",
    description: "Spawns an animated native MC3 modModel instance in 3D space. Use cityId = -1 to render in all cities.",
  },
  {
    name: "mc3.world.set_mesh_pos / set_mesh_visible",
    signature: "set_mesh_pos(id, x, y, z) | set_mesh_visible(id, visible)",
    returns: "boolean",
    category: "world",
    description: "Moves or toggles visibility on a spawned 3D instance.",
  },
  {
    name: "mc3.world.remove_mesh / clear_meshes",
    signature: "remove_mesh(id) | clear_meshes()",
    returns: "boolean / void",
    category: "world",
    description: "Removes one spawned instance or clears all active instances and schedules native modModel cleanup.",
  },
  {
    name: "mc3.world.snap_ground",
    signature: "mc3.world.snap_ground(x, z, topY?, botY?)",
    returns: "number | nil",
    category: "world",
    description: "Probes static city road/terrain height between topY (50.0) and botY (-20.0) for placing pickups flush on pavement.",
  },
  {
    name: "mc3.world.get_flare_positions",
    signature: "mc3.world.get_flare_positions()",
    returns: "{x, y, z}[]",
    category: "world",
    description: "Returns active race flare anchors in the currently loaded city.",
  },

  // Guest Memory
  {
    name: "mc3.mem.read_u8 / read_u32 / read_f32",
    signature: "read_u8(va) | read_u32(va) | read_f32(va)",
    returns: "number | nil",
    category: "mem",
    description: "Bounds-checked read from committed Xbox virtual address space. Returns nil if unmapped.",
  },
  {
    name: "mc3.mem.write_u8 / write_u32 / write_f32",
    signature: "write_u8(va, val) | write_u32(va, val) | write_f32(va, val)",
    returns: "boolean",
    category: "mem",
    description: "Bounds-checked write to committed Xbox virtual address space (rejects non-finite floats and invalid pages).",
  },
];

export const SDK_CLI_COMMANDS = [
  {
    cmd: "./modsdk/bin/mc3dr init \"My Mod\" --lua --author \"Your Name\" -y",
    note: "Scaffold metadata.json, main.lua (or --ts for TypeScript), and override/",
  },
  {
    cmd: "./modsdk/bin/mc3dr convert-obj model.obj -o model.mesh",
    note: "Convert Wavefront .obj + .mtl into native MC3 ASCII version: 1.10 .mesh",
  },
  {
    cmd: "./modsdk/bin/mc3dr validate \"my mod\"",
    note: "Verify metadata.json, script size/syntax, icon.png PNG header, .mesh headers & safe paths",
  },
  {
    cmd: "./modsdk/bin/mc3dr build \"my mod\" -o dist/my-mod.zip",
    note: "Compile TS (if present), auto-convert .obj -> .mesh, validate & bundle into .zip",
  },
];
