# MC3D Remix Android — Modding SDK (`modsdk/`)

Create, validate, and package **Lua 5.4** or **TypeScript** mods for MC3D Remix Android.

> **TypeScript performance**: TypeScript mods compile ahead-of-time to plain **Lua 5.4** (`main.lua`) via **TypeScriptToLua (`tstl`)**. There is **no JavaScript VM** inside the game — zero extra runtime overhead compared to hand-written Lua.

## CLI (`mc3dr`)

Just like `npm init`, run `mc3dr init` to scaffold a mod:

```bash
chmod +x modsdk/bin/mc3dr

# Interactive init (generates metadata.json + main.lua or main.ts)
./modsdk/bin/mc3dr init

# Non-interactive Lua mod
./modsdk/bin/mc3dr init "My Mod" --lua --author "Your Name" -y

# Non-interactive TypeScript mod (compiles to main.lua on build)
./modsdk/bin/mc3dr init "My TS Mod" --ts --author "Your Name" -y

# Validate a mod folder
./modsdk/bin/mc3dr validate "my mod"

# Convert Wavefront .obj (+ .mtl) into native MC3 .mesh (version: 1.10)
./modsdk/bin/mc3dr convert-obj collectibles.obj -o collectibles.mesh

# Compile (if TypeScript), auto-convert .obj -> .mesh, validate, and package into .zip
./modsdk/bin/mc3dr build "my mod" -o dist/my-mod.zip
```

*(Optionally add `modsdk/bin` to your `PATH` so you can run `mc3dr init` from anywhere.)*

## Folder Structure

```text
modsdk/
├── bin/mc3dr                  # CLI entrypoint (`mc3dr init|validate|build|convert-obj`)
├── mc3.d.ts                   # TypeScript definitions for `mc3.*`
├── mc3_types.lua              # LuaLS / VS Code definitions for `mc3.*`
├── tools/
│   ├── mc3dr_cli.py           # CLI implementation
│   ├── validate_mod.py        # Validates metadata.json, entry script, icon.png, .mesh & paths
│   ├── build_mod.py           # Compiles TS, converts .obj -> .mesh, validates & builds .zip
│   ├── obj_to_mesh.py         # Wavefront .obj/.mtl -> native MC3 ASCII .mesh converter
│   └── new_mod.py             # Direct scaffold helper
└── examples/
    ├── hello-world/           # Real working example mod (NOT bundled in the APK)
    │   ├── metadata.json      # Metadata only
    │   ├── main.lua           # Real Lua 5.4 code adding a "Hello World" Main Menu button
    │   └── icon.png           # Icon displayed in Modloader
    └── extra-collectibles/    # Native MC3 3D collectibles example mod in Tokyo (+1 Nitro reward)
        ├── metadata.json
        ├── main.lua
        ├── collectibles.mesh  # Native MC3 3D model converted from collectibles.obj/.mtl
        └── icon.png
```

## `metadata.json` (Metadata Only)

```json
{
  "mod_name": "Hello World",
  "description": "Example Lua 5.4 mod that adds a Hello World button to the Main Menu.",
  "author": "Mininxd",
  "version": "1.0.0",
  "entry": "main.lua"
}
```

Optional fields:
- `entry` (string, default `"main.lua"`): entry Lua script relative to the mod folder.
- `load_order` (number, default `100`): ascending scan order; higher values win `override/` file conflicts.

## Build & Install the Hello World Example

```bash
./modsdk/bin/mc3dr build modsdk/examples/hello-world -o dist/hello-world.zip --folder-name "hello world"
```
Then open the **MC3DR Mods** app icon → **Import Mod (.zip)** → select `hello-world.zip` → **Save & Launch**.

## `mc3` Runtime API

- **Logging**: `mc3.log(...)`, `mc3.warn(...)`, `mc3.error(...)`, `print(...)`, `mc3.version`
- **Mod info & files**: `mc3.mod.name()`, `mc3.mod.folder()`, `mc3.mod.dir()`, `mc3.mod.version()`, `mc3.mod.author()`, `mc3.mod.read_file(rel_path)`, sandboxed `require("module")`
- **Lifecycle**: `mc3.on("init" | "main_menu" | "tick" | "race_start", fn)`
- **Main Menu**: `mc3.menu.add_button(label, fn)` (max 4 per mod, 16 total)
- **UI**: `mc3.ui.dialog(title, message)`, `mc3.ui.toast(message)`
- **Cars & gameplay**: `mc3.car.get_player_pos()`, `mc3.car.get_special_fill()`, `mc3.car.set_special_fill(v)`, `mc3.car.refill_nos()`, `mc3.car.set_special_recharge_mult(m)`, `mc3.car.set_ai_ratio_mult(m)`, `mc3.car.set_rubberband_mult(m)`, `mc3.car.set_bike_nos_bonus(bonus)`
- **Native 3D World Objects (`.mesh` / `.obj`)**: `mc3.world.city_id()`, `mc3.world.city_name()`, `mc3.world.in_gameplay()`, `mc3.world.load_mesh(rel_path)` (native MC3 `.mesh`, or auto-converts `.obj`+`.mtl`), `mc3.world.load_obj(rel_path)`, `mc3.world.spawn_mesh(...)`, `mc3.world.set_mesh_pos(...)`, `mc3.world.set_mesh_visible(...)`, `mc3.world.remove_mesh(...)`, `mc3.world.clear_meshes()`, `mc3.world.snap_ground(x, z, top_y, bot_y)`, `mc3.world.get_flare_positions()`
- **Safe guest memory**: `mc3.mem.read_u8/u32/f32(va)`, `mc3.mem.write_u8/u32/f32(va, val)`
- **Asset overrides**: place files under `override/` mirroring `D:\` disc paths (case-insensitive; save partitions are never overridden).

## Sandbox & Safety

Each mod runs in an isolated Lua 5.4 environment with `math`, `string`, `table`, `utf8`, `pcall`, `xpcall`, `pairs`, `ipairs`, and a mod-scoped `require()`. Host shell/filesystem libraries (`os`, `io`, `package`, `debug`) are disabled, `mc3.mod.read_file` blocks `..` traversal, and every call is guarded by an instruction-count timeout so a buggy script cannot freeze the game.
