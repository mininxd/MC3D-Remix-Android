# MC3D Remix Android — Modding SDK (Lua 5.4)

MC3D Remix Android ships with an embedded **Lua 5.4.7** Modding SDK (`mc3`). Every mod is a folder containing metadata (`mod_data.json`) and real mod code (`main.lua`) — plus optional `icon.png` and `override/` disc asset replacements.

No mods are pre-installed in the APK. Players install mods using **Advanced Options → Install Mod (.zip)**.

## Folder Structure

All mods live under `mc3dr/mods/` on device storage (`/storage/emulated/0/mc3dr/mods/` or `/sdcard/mc3dr/mods/`):

```text
mc3dr/
└── mods/
    └── hello world/               # One folder per mod (spaces are allowed)
        ├── mod_data.json          # Metadata only
        ├── main.lua               # Mod entry script (real Lua 5.4 code)
        ├── icon.png               # Optional icon shown in Advanced Options
        ├── .disabled              # Optional marker created when toggled off
        └── override/              # Optional asset overrides mapped to D:\ (CD-ROM)
            └── ...                # Mirrors the relative paths inside the game disc
```

## Installing Mods

1. Open **Advanced Options** from the **Main Menu**.
2. Tap **Install Mod (.zip)** and select your mod `.zip`.
   - Both flat zips (`mod_data.json` + `main.lua` at root) and single-folder zips (`<mod name>/mod_data.json` + `main.lua`) are supported.
   - Zip Slip paths (`..`, absolute paths) and `__MACOSX/` / `.DS_Store` metadata are safely blocked/skipped.
3. Toggle mods on or off with the switch (creates/removes `.disabled`).
4. Tap **Apply & Restart** to reload scripts, Main Menu buttons, and asset overrides cleanly.

## `mod_data.json` (Metadata Only)

`mod_data.json` only describes the mod:

```json
{
  "mod_name": "Hello World",
  "description": "Sample Lua mod that adds a Hello World button to the Main Menu.",
  "author": "MC3DR Team",
  "version": "1.0.0"
}
```

| Field | Type | Required | Default | Notes |
| --- | --- | --- | --- | --- |
| `mod_name` | string | Yes | Folder name | Display name shown in **Advanced Options**. |
| `description` | string | Yes | `""` | Short summary shown under the title. |
| `author` | string | Yes | `"Unknown"` | Author name. |
| `version` | string | Yes | `"1.0.0"` | Version string. |
| `entry` | string | No | `"main.lua"` | Relative path to the Lua entry script inside the mod folder. |
| `load_order` | number | No | `100` | Ascending load order. Higher values win `override/` file conflicts. |

## Writing a Mod (`main.lua`)

Each enabled mod runs inside its own sandboxed Lua 5.4 environment with the `mc3` SDK table. Safe standard libraries (`math`, `string`, `table`, `utf8`, `pcall`, `xpcall`, `pairs`, `ipairs`, etc.) are available; shell/host filesystem libraries (`os`, `io`, `package`, `debug`) are disabled, and each call has an instruction limit to prevent infinite loops from freezing the game.

### Sample: Hello World (`hello-world.zip`)

```lua
local clicks = 0

mc3.log("Loaded " .. mc3.mod.name() .. " v" .. mc3.mod.version())

mc3.on("init", function()
    mc3.log("SDK v" .. mc3.version .. " initialized")
end)

mc3.menu.add_button("Hello World", function()
    clicks = clicks + 1
    mc3.ui.dialog(
        "Hello World",
        "Hello from main.lua!\nButton pressed: " .. tostring(clicks) .. " time(s)"
    )
end)
```

## `mc3` SDK API Reference

### Logging
- `mc3.log(...)` / `print(...)` — info log tagged `[MOD:<folder>]`
- `mc3.warn(...)` — warning log
- `mc3.error(...)` — error log
- `mc3.version` — SDK version string (`"1.0"`)

### Mod Metadata & Safe File Reads
- `mc3.mod.name()` — `mod_name`
- `mc3.mod.folder()` — folder name inside `mc3dr/mods/`
- `mc3.mod.dir()` — full path to the mod folder
- `mc3.mod.version()` — `version`
- `mc3.mod.author()` — `author`
- `mc3.mod.read_file(rel_path)` — safely reads a file inside the mod's own folder (up to 512 KiB; blocks `..`)

### Lifecycle Events
- `mc3.on(event, fn)` — registers a callback for:
  - `"init"` — once after all enabled mods load
  - `"main_menu"` — when entering the Main Menu
  - `"tick"` — per gameplay update tick (zero overhead when no mod registers `"tick"`)
  - `"race_start"` — reserved hook for race starts

### Main Menu & UI
- `mc3.menu.add_button(label, callback)` — adds a real Main Menu button right after **Advanced Options** whose Lua `callback()` runs when clicked (max 4 per mod, 16 total). Returns `true` if registered.
- `mc3.ui.dialog(title, message)` — displays a native dialog.
- `mc3.ui.toast(message)` — displays a short toast message.

### Vehicles & Gameplay
- `mc3.car.get_player_pos()` — returns `{ x, y, z }` or `nil` if not in a car
- `mc3.car.get_special_fill()` — returns `0.0..1.0` or `nil`
- `mc3.car.set_special_fill(value)` — sets special meter (`0.0..1.0`), returns `true` if applied
- `mc3.car.refill_nos()` — refills player NOS to equipped capacity, returns `true` if applied
- `mc3.car.set_special_recharge_mult(mult)` — scales special recharge rate (`0.1..5.0`)
- `mc3.car.set_ai_ratio_mult(mult)` — scales AI speed ratio (`0.1..4.0`)
- `mc3.car.set_rubberband_mult(mult)` — scales AI rubberbanding (`0.0..3.0`)

### Safe Guest Memory Access (Power Modders)
All `mc3.mem.*` helpers are bounds-checked via `game::safe_mem` so invalid addresses return `nil` / `false` instead of crashing:
- `mc3.mem.read_u8(va)`, `mc3.mem.read_u32(va)`, `mc3.mem.read_f32(va)`
- `mc3.mem.write_u8(va, val)`, `mc3.mem.write_u32(va, val)`, `mc3.mem.write_f32(va, val)`

## Replacing Cars & Disc Assets (`override/`)

Any regular file placed under `mc3dr/mods/<mod name>/override/` transparently overrides the matching path on the game disc (`D:\` / `\DEVICE\CDROM0`). Path matching is case-insensitive; save partitions (`E:`, `C:`, `X:`, `Y:`, `Z:`) are never overridden. Higher `load_order` mods win conflicts.

## Optional Icon (`icon.png`)

Place `icon.png` directly beside `mod_data.json` inside `mc3dr/mods/<mod name>/icon.png`. **Advanced Options** displays it automatically beside the mod title.
