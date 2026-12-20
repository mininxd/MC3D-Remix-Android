# MC3D Remix Android — Modding SDK (`modsdk/`)

A real, working toolkit for creating, validating, and packaging **Lua 5.4** mods for MC3D Remix Android.

## What's Inside

```text
modsdk/
├── README.md                  # SDK quick start & API reference
├── mc3_types.lua              # LuaLS / VS Code type definitions (autocomplete + docs)
├── tools/
│   ├── new_mod.py             # Scaffold a new mod project
│   ├── validate_mod.py        # Validate mod_data.json, Lua syntax, icon.png & paths
│   └── build_mod.py           # Validate & package a mod folder into an installable .zip
└── examples/
    └── hello-world/           # Real working example mod (NOT bundled in the APK)
        ├── mod_data.json      # Metadata only
        ├── main.lua           # Lua 5.4 code adding a "Hello World" Main Menu button
        └── icon.png           # Mod icon displayed in the Mods manager
```

## Quick Start

### 1. Create a New Mod
```bash
python3 modsdk/tools/new_mod.py "My Mod" --author "Your Name" --description "What it does"
```
This scaffolds `my mod/` with `mod_data.json`, `main.lua`, and an empty `override/` folder.

### 2. Validate Your Mod
```bash
python3 modsdk/tools/validate_mod.py "my mod"
```
Checks:
- `mod_data.json` is valid JSON with `mod_name`, `description`, `author`, `version`
- `entry` script exists (default: `main.lua`), safe path, optional `luac -p` syntax check
- `icon.png` has a valid PNG header (if present)
- No path traversal (`..`, absolute paths) inside the mod folder

### 3. Build an Installable `.zip`
```bash
python3 modsdk/tools/build_mod.py "my mod" -o dist/my-mod.zip
```
Or build the included **Hello World** example:
```bash
python3 modsdk/tools/build_mod.py modsdk/examples/hello-world -o dist/hello-world.zip --folder-name "hello world"
```
Then open the game → **Advanced Options** → **Install Mod (.zip)** → select the `.zip` → **Apply & Restart**.

## VS Code Autocomplete (`mc3_types.lua`)

Install the **Lua (sumneko)** extension and point `.luarc.json` at `modsdk/mc3_types.lua`:

```json
{
  "runtime.version": "Lua 5.4",
  "workspace.library": ["./modsdk"]
}
```

## `mod_data.json` Schema (Metadata Only)

```json
{
  "mod_name": "Hello World",
  "description": "Example Lua 5.4 mod that adds a Hello World button to the Main Menu.",
  "author": "MC3DR Team",
  "version": "1.0.0"
}
```

Optional metadata fields:
- `entry` (string, default `"main.lua"`): entry Lua script relative to the mod folder.
- `load_order` (number, default `100`): ascending scan order; higher values win `override/` file conflicts.

## `mc3` Lua 5.4 Runtime API Summary

- **Logging**: `mc3.log(...)`, `mc3.warn(...)`, `mc3.error(...)`, `print(...)`, `mc3.version`
- **Mod info**: `mc3.mod.name()`, `mc3.mod.folder()`, `mc3.mod.dir()`, `mc3.mod.version()`, `mc3.mod.author()`, `mc3.mod.read_file(rel_path)`
- **Lifecycle**: `mc3.on("init" | "main_menu" | "tick" | "race_start", fn)`
- **Main Menu**: `mc3.menu.add_button(label, fn)` (max 4 per mod, 16 total)
- **UI**: `mc3.ui.dialog(title, message)`, `mc3.ui.toast(message)`
- **Cars & gameplay**: `mc3.car.get_player_pos()`, `mc3.car.get_special_fill()`, `mc3.car.set_special_fill(v)`, `mc3.car.refill_nos()`, `mc3.car.set_special_recharge_mult(m)`, `mc3.car.set_ai_ratio_mult(m)`, `mc3.car.set_rubberband_mult(m)`
- **Safe guest memory**: `mc3.mem.read_u8/u32/f32(va)`, `mc3.mem.write_u8/u32/f32(va, val)`
- **Asset overrides**: place files under `override/` mirroring `D:\` disc paths (case-insensitive; save partitions are never overridden).

## Sandbox & Safety

Each mod runs in an isolated Lua 5.4 environment with `math`, `string`, `table`, `utf8`, `pcall`, `xpcall`, `pairs`, `ipairs`, etc. Host shell/filesystem libraries (`os`, `io`, `package`, `debug`) are disabled, `mc3.mod.read_file` blocks `..` traversal, and every call is guarded by an instruction-count timeout so a buggy script cannot freeze the game.
