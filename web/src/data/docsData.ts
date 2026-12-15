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
    title: "Installation & Game Files",
    summary: "Requirements, folder placement, storage permission, and Verify Files.",
    keywords: ["apk", "sdcard", "mc3dr", "iso", "xbe", "verify files", "storage", "android 10", "arm64", "vulkan"],
  },
  {
    id: "multiplayer",
    shortTitle: "Online MP",
    title: "Online Cruise & Race Rooms",
    summary: "Green optional race circles, headlights room flow, countdown sync, and Server Status.",
    keywords: ["multiplayer", "online", "room", "host", "green circle", "flare", "headlights", "countdown", "waiting for players", "server status", "user id"],
  },
  {
    id: "controls",
    shortTitle: "Controls",
    title: "Touchscreen & Gamepad Controls",
    summary: "On-screen touch controls, Hydraulics, Quick Chat, and Xbox / Bluetooth gamepad radial.",
    keywords: ["controls", "touch", "touchscreen", "gamepad", "controller", "xbox", "quick chat", "right stick", "hydraulics", "brake", "lock gas"],
  },
  {
    id: "cheats",
    shortTitle: "Cheats",
    title: "Cheats & Fair Play Rules",
    summary: "PublicCheat room isolation, Arcade Mode host rule, and Zone special fair-play lock.",
    keywords: ["cheats", "publiccheat", "arcade", "zone", "roar", "agro", "specials", "custom room", "fair play"],
  },
  {
    id: "audio-graphics",
    shortTitle: "Audio & GPU",
    title: "Audio Engine & Vulkan Renderer",
    summary: "SPSC OpenSL ES / AAudio selector, Vulkan 1.1 D3D8 translation, and multi-car rendering.",
    keywords: ["audio", "opensl es", "aaudio", "stutter", "vulkan", "d3d8", "bumpers", "lod", "debug", "logs"],
  },
  {
    id: "build",
    shortTitle: "Architecture",
    title: "Project Layout & Building",
    summary: "Static recompilation partitions, Android host modules, and building from source.",
    keywords: ["architecture", "gradle", "build", "cmake", "xdk 5849", "recomp", "sdl3", "server", "rust"],
  },
  {
    id: "troubleshooting",
    shortTitle: "Fixes",
    title: "Troubleshooting",
    summary: "Solutions for missing files, audio stutter, locked public rooms, and room sync.",
    keywords: ["troubleshoot", "fix", "error", "missing", "stuttering", "crash", "cannot join", "public"],
  },
];

export interface CheatEntry {
  code: string;
  aliases?: string[];
  category: "port" | "native";
  effect: string;
  mpRule: "public" | "public-cheat" | "host-arcade";
  caseSensitive?: boolean;
}

export const CHEAT_LIST: CheatEntry[] = [
  // Custom Android Port Cheats (8)
  {
    code: "AMSSRBLHGSHARK",
    category: "port",
    effect: "Adds $5,000 cash to your Career bankroll.",
    mpRule: "public",
  },
  {
    code: "FULLTHROTTLE",
    category: "port",
    effect: "Automatically regenerates Nitrous (NOS) once depleted.",
    mpRule: "public-cheat",
  },
  {
    code: "SECRETDEALER",
    category: "port",
    effect: "Unlocks locked REMIX (Special Edition) cars for purchase in the Showroom.",
    mpRule: "public",
  },
  {
    code: "GHOSTTOWN",
    aliases: ["GENOSIDA"],
    category: "port",
    effect: "Removes city traffic. In PublicCheat rooms, the host traffic setting syncs to all peers.",
    mpRule: "public-cheat",
  },
  {
    code: "ZEROCOST",
    category: "port",
    effect: "Makes vehicles, parts, and upgrades free in the Garage and Showroom.",
    mpRule: "public",
  },
  {
    code: "ARCADE",
    category: "port",
    effect: "Enables Arcade power-up pickups in normal Career races. In multiplayer, active only when enabled by the room host.",
    mpRule: "host-arcade",
  },
  {
    code: "DELIVERY",
    category: "port",
    effect: "Unlocks all cities in Career mode.",
    mpRule: "public",
  },
  {
    code: "BETAVER",
    category: "port",
    effect: "Reveals Beta Features inside Networking Options (Dynamic Player LOD and Ghost Mode).",
    mpRule: "public",
  },

  // Native MC3: DUB Edition Remix Cheats (13)
  {
    code: "ontheroad",
    category: "native",
    effect: "Disables vehicle damage.",
    mpRule: "public-cheat",
  },
  {
    code: "hyperagro",
    category: "native",
    effect: "Increases Agro special impact force and physics aggression.",
    mpRule: "public-cheat",
  },
  {
    code: "allin",
    category: "native",
    effect: "Forces Zone special ability on any vehicle (disabled automatically during MP races).",
    mpRule: "public-cheat",
  },
  {
    code: "dfens",
    category: "native",
    effect: "Forces Agro special ability on any vehicle.",
    mpRule: "public-cheat",
  },
  {
    code: "Rjnr",
    category: "native",
    effect: "Forces Roar special ability on any vehicle.",
    mpRule: "public-cheat",
    caseSensitive: true,
  },
  {
    code: "roadtrip",
    aliases: ["crosscountry", "urbansprawl"],
    category: "native",
    effect: "Unlocks all cities in Arcade mode.",
    mpRule: "public",
  },
  {
    code: "kubmir",
    category: "native",
    effect: "Adds $1 to Career cash.",
    mpRule: "public",
  },
  {
    code: "rimbuk",
    category: "native",
    effect: "Subtracts $1 from Career cash.",
    mpRule: "public",
  },
  {
    code: "trythisathome",
    category: "native",
    effect: "Equips the Flaming Skull driver head.",
    mpRule: "public",
  },
  {
    code: "getheadj",
    aliases: ["gethead0"],
    category: "native",
    effect: "Equips the Smiley driver head.",
    mpRule: "public",
  },
  {
    code: "getheadk",
    aliases: ["gethead1"],
    category: "native",
    effect: "Equips the Pumpkin driver head.",
    mpRule: "public",
  },
  {
    code: "getheadl",
    aliases: ["gethead2"],
    category: "native",
    effect: "Equips the Bunny driver head.",
    mpRule: "public",
  },
  {
    code: "getheadm",
    aliases: ["gethead3"],
    category: "native",
    effect: "Equips the Snowman driver head.",
    mpRule: "public",
  },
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
      "Confirm that 'All files access' (Manage External Storage) is granted in Android settings and your legal Midnight Club 3: DUB Edition Remix ISO or extracted files (default.xbe, assets_x.dat) are inside /storage/emulated/0/mc3dr/. From the Main Menu Options screen, open Verify Files to inspect file integrity without touching your saved game options.",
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
