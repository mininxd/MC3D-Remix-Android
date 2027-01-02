# MCDK: MC3D Remix Android modding SDK (`modsdk/`)

Create, convert 3D assets, validate, and package **Lua 5.4** or **TypeScript** mods for MC3D Remix Android.

> **TypeScript performance**: TypeScript mods compile ahead-of-time to plain **Lua 5.4** (`main.lua`) via **TypeScriptToLua (`tstl`)**. There is **no JavaScript VM** inside the game — zero extra runtime overhead compared to hand-written Lua.

---

## CLI (`mcdk`, alias `mc3dk`)

Install MCDK:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash
```

Installation finishes by showing the command help. Type `mcdk init` for interactive setup. Run `mcdk` or `mcdk -h` to show help again, and use `mcdk <command> -h` for a specific command.

The one-line command executes the downloaded installer. To inspect it first, [read it on GitHub](https://github.com/mininxd/MC3D-Remix-Android/blob/main/install_sdk.sh), or download with `curl -fL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh -o install_sdk.sh` before running `bash install_sdk.sh`.

Supported terminals are Bash on Linux, macOS, and Termux, or WSL on Windows. Downloads need curl or wget. The installer uses an existing Python 3.10+ runtime or installs one on supported x86_64/ARM64 Linux/macOS and Termux systems. Private-runtime installation also needs tar and sha256sum or shasum. TypeScript authoring requires Node.js and npm for TypeScriptToLua.

The alias `mc3dk` accepts the same commands. Start a project with:

```bash
mcdk init
```

Setup asks for the mod name, version, description, author, language, and project folder. Inside the resulting project folder:

```bash
mcdk validate .
mcdk build .
```

TypeScript projects need `npm install` in the project folder before packaging. To convert a mesh separately, use `mcdk convert-obj model.obj -o model.mesh`.

`mcdk build` options:
- `-o, --output <path>`: Output `.zip` path (defaults to `dist/<slug>.zip`).
- `--folder-name <name>`: Custom top-level folder name inside the archive.
- `--flat`: Package `metadata.json` directly at archive root instead of a subfolder.
- `--skip-validate`: Skip `validate_mod` checks.
- `--no-convert-obj`: Skip automatic `.obj` -> `.mesh` conversion during build.

`mcdk convert-obj` options:
- `-o, --output <path>`: Output `.mesh` path (defaults to `<input>.mesh`).
- `--scale <factor>`: Uniform vertex coordinate scale factor (default `1.0`).
- `--center`: Center vertices around the bounding-box origin.

`mcdk validate` also checks literal `register_vehicle` tables in Lua. For OBJ vehicles it
checks that rider, wheel, detail and appearance groups exist in the referenced OBJ.
It checks literal appearance IDs, prices, paint materials, texture files and UV use. It reports
duplicate detail IDs, unsupported detail states, invalid vehicle classes, oversized detail
or wheel lists, invalid literal wheel radii, missing OBJ files, and calls that reference
unknown detail IDs. Dynamic Lua values receive a warning when static inspection cannot
resolve them.

Contributors can run the SDK metadata regression tests with
`python3 -m unittest discover -s modsdk/tests -p 'test_*.py'`.

The command is installed in `~/.local/bin` by default, or `$PREFIX/bin` in Termux. Follow the installer’s PATH instruction if your shell does not already search that directory.

`mcdk sdk-path` prints the installed SDK directory. New installations use `~/.local/share/mcdk` (or `$XDG_DATA_HOME/mcdk`); `MCDK_HOME` overrides it. The directory contains the type definitions, `examples/`, `llm.txt`, and `skills/modsdk/SKILL.md`; the original checkout is not needed afterward. AI tools can read `llm.txt` for a compact reference or load the skill from `skills/modsdk/`. Existing managed `mc3dr` installations can keep their old directory to preserve private Python paths while upgrading the command names.

To make the skill discoverable by an Agent Skills-compatible tool, copy `skills/modsdk/` from the installed SDK into the tool's project or user skills directory as `modsdk/`.

To use a local checkout as the installation source, run `bash install_sdk.sh` from its root. To update from GitHub, rerun the one-line installer. You can append options with `| bash -s -- --ref main`; the installer resolves the requested revision to one commit before downloading its SDK files.

Use `--dir <bin_dir>` and `--sdk-dir <sdk_dir>` for custom locations. Remove the managed installation and both launchers with `bash "$(mcdk sdk-path)/install_sdk.sh" --uninstall`, supplying the same custom options if used. Keep your mod projects outside the SDK directory, because uninstall removes its installed contents. For contributor-only source execution, `modsdk/bin/mcdk` and `modsdk/bin/mc3dk` are available from a checkout and require a compatible Python installation.

---

## Folder Structure

```text
modsdk/
├── bin/mcdk                         # Primary CLI entrypoint
├── bin/mc3dk                        # Alias for mcdk
├── llm.txt                          # Short reference for AI coding tools
├── mc3.d.ts                         # TypeScript definitions for `mc3.*`
├── mc3_types.lua                    # LuaLS / VS Code definitions for `mc3.*`
├── skills/
│   └── modsdk/SKILL.md              # Installable Agent Skill for MCDK projects
├── tools/
│   ├── mcdk_cli.py                  # CLI dispatcher
│   ├── obj_to_mesh.py               # Wavefront .obj/.mtl -> native MC3 ASCII .mesh (v1.10) converter
│   ├── validate_mod.py              # Validates metadata, scripts, assets & vehicle attachments
│   └── build_mod.py                 # Compiles TS, converts .obj -> .mesh, validates & builds .zip
└── examples/
    ├── hello-world/                 # Minimal Main Menu button + dialog example (NOT bundled in APK)
    │   ├── metadata.json
    │   ├── main.lua
    │   └── icon.png
    └── extra-collectibles/          # 12 native MC3 .mesh collectibles in Tokyo -> +1 Bike Nitro
        ├── metadata.json
        ├── main.lua
        ├── collectibles.mesh
        ├── collectibles.obj
        ├── collectibles.mtl
        └── icon.png
```

---

## `metadata.json` Schema

```json
{
  "mod_id": "hello_world",
  "mod_name": "Hello World",
  "description": "Example Lua 5.4 mod that adds a Hello World button to the Main Menu.",
  "author": "Your Name",
  "version": "1.0.0",
  "entry": "main.lua",
  "load_order": 100
}
```

Required fields:
- `mod_name` (string): Display name shown in the Modloader.
- `description` (string): Short summary shown in Modloader details.
- `author` (string): Creator attribution.
- `version` (string): Semantic version string.

Optional fields:
- `mod_id` (string): Stable metadata identifier, 1–64 lowercase ASCII letters, digits, dots, underscores, or hyphens. `mcdk init` automatically generates a UUIDv4. Keep it unchanged across updates and edit it if another mod already uses the same ID. Existing projects without `mod_id` validate with a warning.
- `category` (string, optional): Lowercase category slug (e.g. `"vehicle"`, `"others"`), 1–32 ASCII letters, digits, underscores, or hyphens. Prompted optionally during `mcdk init` (or passed with `--category`).
- `sub_category` (string, optional): Lowercase sub-category slug (e.g. `"cars"`, `"bike"`), 1–32 ASCII letters, digits, underscores, or hyphens. Prompted optionally during `mcdk init` (or passed with `--sub-category`).
- `entry` (string, default `"main.lua"`): Entry Lua script relative to the mod folder (max `512 KiB`).
- `load_order` (number, default `100`): Ascending scan order; higher `load_order` wins `override/` file conflicts.

### Modloader settings (`settings.json`)

Mods may include a root-level `settings.json` containing up to 32 editable options as a read-only config schema and default values. The Android modloader lets players edit integers (`0..999999999`), booleans, and folder paths via a built-in folder picker, then saves user-adjusted values to `saves.dat` (keeping `settings.json` untouched):

```json
{
  "button": "Custom Radio",
  "radio_folder": {
    "name": "Custom Radio",
    "type": "folder",
    "value": "",
    "description": "Folder containing .mp3, .m4a, .ogg, .flac, or .wav tracks"
  },
  "shuffle": {
    "name": "Shuffle",
    "type": "bool",
    "value": false
  },
  "volume_pct": {
    "name": "Volume (%)",
    "value": 100,
    "min": 0,
    "max": 200,
    "templates": { "50%": 50, "100%": 100, "150%": 150 }
  }
}
```

Flat integer (`"cash": 5000`) or flat boolean (`"shuffle": true`) keys are also supported. Read defaults from `settings.json` via `mc3.mod.read_file("settings.json")`, then overlay saved user values from `saves.dat` via `mc3.mod.load_saves()` (a JSON object mapping each setting key to its saved value). Note: `"type": "folder"` lets the user pick any local/SD folder with **MC3DR Mods**' Android folder picker and stores its device path string directly in `saves.dat`.

---

## Native 3D Objects (`.mesh` & `.obj`)

MC3D Remix renders 3D world mods directly through MC3's native `mshFile` -> `modModel` + `modShader` engine pass inside `sub_0021E110`:
- **Pre-convert locally**: `mcdk convert-obj model.obj -o model.mesh` converts `.obj` + `mtllib .mtl` (`Ka`, `Kd`, `Ks`, `Ns`) into MC3 native ASCII `version: 1.10` `.mesh` packets split per material.
- **Auto-conversion on build & runtime**: `mcdk build` automatically generates missing/stale `.mesh` files beside `.obj` assets. Even if you pass a `.obj` to `mc3.world.load_mesh("model.obj")`, the Android engine converts and caches it to native `.mesh` on first load.
- **Multi-material packets**: Each `mtl #<idx>` block (`Chrome_Silver`, `Dark_Gunmetal_Core`, etc.) is mapped to a dedicated `modShader` bucket and receives per-material `Diffuse`, `Ambient`, `Specular`, and `Power` during draw.

---

## Install & Test on Android

1. Build a `.zip` package:
   ```bash
    mcdk build "$(mcdk sdk-path)/examples/extra-collectibles" -o collectible.zip
   ```
2. Open **MC3DR Mods** from your Android launcher. On **Installed**, tap **+** and select `collectible.zip`.
3. Enable the mod and tap **Launch**. Test the mod before sharing it.

To submit a ZIP for review, open **Options > Submit Mods**. Keep the same top-level folder name when updating a mod. The installer preserves `save.dat`, `saves.dat`, vehicle appearance records, and the enabled setting when replacing that folder.

Players can also open **Library**, tap **Download**, and review the mod and destination before choosing **Install** or **Replace**. Library rows show the mod name, author, version, and description from `metadata.json`, and **Details** exposes the formatted or raw `metadata.json` plus the complete ZIP file inventory and sizes before installation. Packages up to 4 MiB are previewed automatically; larger packages show their download size and fetch the preview only when **Details** is opened. Preview reads use a temporary cache file and never stage or modify `mc3dr/mods/`. The Library lists ZIPs directly from the `mc3dr-mod` bucket. GitHub Actions uses `ACCESSKEY_MC3DR_MOD` and `PRIVATEACCESSKEY_MC3DR_MOD` for the Library. The APK includes these credentials, so grant only `ListBucket` and `GetObject` on `mc3dr-mod`. Verify Files uses a separate key.

---

## Complete `mc3` Runtime API Reference

All runtime globals live inside the sandboxed `mc3` table (`mc3.d.ts` for TypeScript, `mc3_types.lua` for LuaLS).

### Core & Lifecycle

| Symbol | Signature | Description |
| :--- | :--- | :--- |
| `mc3.version` | `string` | SDK runtime version string (`"0.1.34"`). |
| `mc3.log` | `mc3.log(...args)` | Logs an info line tagged with the mod's folder name. |
| `mc3.warn` | `mc3.warn(...args)` | Logs a warning line tagged with the mod's folder name. |
| `mc3.error` | `mc3.error(...args)` | Logs an error line tagged with the mod's folder name. |
| Log file | `mods/<folder>.log` | Appends load status, log calls, mesh diagnostics and Lua errors. A new line that would exceed 1 MiB starts a fresh file. |
| `print` | `print(...args)` | Redirected safely to `mc3.log(...)`. |
| `mc3.on` | `mc3.on(event, callback)` | Registers a listener for `"init"`, `"main_menu"`, `"tick"`, `"race_start"`, or `"radio_track"`. |
| `require` | `require(modulePath)` | Sandboxed module loader scoped strictly inside the mod folder. |

Events:
- `"init"`: Fired once after all enabled mods finish loading.
- `"main_menu"`: Fired when entering the Main Menu.
- `"tick"`: Fired per rendered frame during the active update tick (guard gameplay logic with `mc3.world.in_gameplay()`).
- `"race_start"`: Fired when an event/race session starts.
- `"radio_track"`: Fired when Custom Radio starts or advances to a track.

---

### Mod Identity, Files & Persistent Save Data (`mc3.mod`)

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.mod.name()` | `string` | `mod_name` from `metadata.json`. |
| `mc3.mod.folder()` | `string` | Folder name inside `mc3dr/mods/`. |
| `mc3.mod.dir()` | `string` | Absolute device path to this mod directory. |
| `mc3.mod.version()` | `string` | `version` from `metadata.json`. |
| `mc3.mod.author()` | `string` | `author` from `metadata.json`. |
| `mc3.mod.read_file(rel_path)` | `string \| nil, string \| nil` | Reads a file inside this mod folder (max `512 KiB`; blocks `..` and absolute paths). |
| `mc3.mod.save_data(data)` | `boolean` | Persists string data to `save.dat` inside this mod's folder (max `64 KiB`). |
| `mc3.mod.load_data()` | `string \| nil` | Loads previously saved string from `save.dat`, or `nil` if none exists. |
| `mc3.mod.save_saves(data)` | `boolean` | Persists user option overrides (JSON) to `saves.dat` inside this mod's folder (max `64 KiB`). |
| `mc3.mod.load_saves()` | `string \| nil` | Loads user option overrides from `saves.dat`, or `nil` if none exists. |

---

### Main Menu & Native Android UI (`mc3.menu`, `mc3.ui`)

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.menu.add_button(label, callback)` | `boolean` | Appends a button on the native Main Menu right after **Options** (max `4` per mod, `16` total across all enabled mods). |
| `mc3.ui.dialog(title, message?)` | `void` | Displays a native Android alert dialog with `title` and optional `message`. |
| `mc3.ui.toast(message)` | `void` | Shows a short Android toast banner at screen bottom. |
| `mc3.ui.text(message, position?, sec?, argb?)` | `void` | Gameplay text at `left`, `center` (default), or `right`. Defaults to 2 seconds and white. Empty text clears that position. |
| `mc3.ui.banner(title, sub?, sec?, tCol?, sCol?, position?)` | `void` | Two lines in the same HUD position. The default is center. |
| `mc3.ui.collectible_splash(count_or_text, total?)` | `boolean` | Triggers MC3's native `hudSplashManager` collectible splash (pass `(count, total)` for localized format, or a custom message). |

---

### Add a garage car (`mc3.car.register_vehicle`, SDK 0.1.7)

SDK 0.1.8 accepts original Wavefront files. Put the OBJ and its referenced MTL together in your mod and build with `--no-convert-obj`. The loader reads the files directly and triangulates polygons in memory. It uses positions, normals and material colors. SDK 0.1.31 also reads UVs for materials with explicit appearance textures. The loader ignores MTL texture maps. Export concave polygons as triangles for accurate surfaces. Large models cost memory and frame time.

```lua
local ok, reason, id = mc3.car.register_vehicle({
    id = "tourer", name = "Tourer", class = "Exotic",
    obj = "models/tourer.obj", units = 0.01, axes = "-x z y",
    customization = "color", paint_name = "bodywork",
    wheels = {
        {groups = "tire_fl rim_fl", x = -0.7, y = 0.34, z = -1.2, radius = 0.34, steer = true},
    },
})
assert(ok, reason)
```

`units` is meters per source unit (default 1). `axes` specifies the signed source axes for game X, Y and Z (default `x y z`). Each wheel lists space-separated object or group names and a pivot in game meters. Unlisted geometry stays on the body. Omit `wheels` for fixed wheels. Set `paint_name` to the exact `usemtl` name for body color. The loader accepts up to five million triangles and 256 materials per OBJ.

`register_vehicle` returns `true, nil, vehicle_id` on success. Compare this session ID with `mc3.car.current_vehicle_id()` to identify the selected profile car. IDs 0–101 are reserved for native models. New definitions receive IDs starting at 102. Registration order can change on reload. Save identity uses the mod folder and string `id`. The game still uses the stock model number for physics and collision lookup.

Register the car when `main.lua` loads, before entering the garage. SDK 0.1.32 adds `mc3.car.get_garage_status(id)` for checking whether a registered vehicle has reached the owned list. Pass the string or session ID. The result is `nil` for an unknown vehicle or another mod's car. Otherwise it includes `id`, `name`, `class`, `vehicle_id`, `selected`, and `status`. `physics` gives the assigned donor if owned or the requested key if specified. Reading this snapshot never changes the profile.

| `status` | Meaning |
|---|---|
| `pending` | Waiting for a valid profile with a first car, the model list, or the next garage sync. |
| `owned` | The car has a one-based `slot` in the current garage. `selected` indicates the active profile vehicle. |
| `full` | All 30 slots are occupied. Free a slot and reenter the garage. |
| `no_donor` | No eligible showroom record matches the class and optional `physics` key. |

During driving, MC3DR probes the static road surface beneath each configured wheel and raises the rendered custom vehicle by at most 1 meter when a wheel would intersect that surface. Vehicles without wheel attachments use the lowest point in the body mesh. This keeps the visible model above roads while leaving the donor vehicle's handling and physical collision unchanged. Binary `.mesh` files do not expose a ground point to the SDK, so automatic body alignment for those meshes is unavailable.

#### Vehicle appearance (SDK 0.1.31)

Use `customization="appearance"` to register paint channels, parts or nitrous kits. The following example assumes the OBJ has materials `paint` and `trim`, separate groups for both spoilers, and texture coordinates on every `paint` face.

```lua
local ok, reason = mc3.car.register_vehicle({
    id="coupe", name="Club Coupe", class="Tuner", obj="coupe.obj",
    customization="appearance", paint_name="paint",
    appearance={
        secondary_name="trim", nos=true,
        textures={paint="body.bgra"}, -- SDK 0.1.32: base texture under the livery or vinyl
        options={
            {category="spoiler", id="original", stock=true, groups="stock_wing"},
            {category="spoiler", id="sport", name="Sport wing", price=250, groups="sport_wing"},
            {category="livery", id="race", material_name="paint", texture="race.bgra"},
            {category="vinyls", id="stripe", material_name="paint", texture="stripe.bgra"},
            {category="nitro", id="twin", bottles=2},
        },
    },
})
assert(ok, reason)
```

`mc3.car.get_appearance_options("coupe")` returns the declared options in order, with `category`, `id`, `name`, `price`, `bottles`, `stock` and `installed`. `get_appearance` returns the installed colors, `nos` and an `options` table keyed by category. Both getters return `nil` for another mod's car or a vehicle without appearance support. To change one selection while keeping the others, read the current state first:

```lua
local style = assert(mc3.car.get_appearance("coupe"))
style.secondary = {r=70, g=82, b=96}
style.options.spoiler = "sport"
assert(mc3.car.set_appearance("coupe", style))
```

`set_appearance` replaces the entire state without charging the player. Omit a category or select its stock ID to restore that part. `reset_appearance(id)` clears all overrides. Both return `false` on invalid input or a failed save. The SDK writes `appearance-<tag>.dat` atomically inside the mod folder. The tag depends on the folder and string vehicle ID, so keep both stable across updates. This state is shared across game profiles on the device. The packager excludes these files.

* Paint: use `paint_name` on the vehicle and `secondary_name` / `tertiary_name` inside `appearance` for distinct OBJ materials. Native meshes take zero-based `paint_material`, `secondary_material` and `tertiary_material` indices instead. A color accepts `{r,g,b}` or named channels. If any channel exceeds 1, the SDK divides all three by 255. Getters return normalized values. A selected option's `color` overrides the corresponding channel. Later declarations win ties on the same material.
* Parts: use up to 64 options. Category and option IDs accept 1 to 32 ASCII letters, digits, dots, underscores or hyphens. Each category can have one free `stock=true` option. Give each part its own space-separated OBJ `groups`. Only the active groups draw. A `wheels` replacement needs one group per wheel, in axle order, and inherits each wheel's steering and rotation.
* Textures: use `material_name` with a relative `.bgra` file containing square, row-major BGRA8 pixels. Each side must be a power of two from 1 through 1024. The vehicle texture budget is 16 MiB across registrations. Reusing the same path within a car shares its texture. A `vinyls` texture blends over the livery or paint using its alpha. OBJ `vt` coordinates use the usual bottom-left origin.
* Base textures (SDK 0.1.32): `appearance.textures` maps up to 256 OBJ material names to relative BGRA8 paths. Every face using a mapped material needs UVs. These maps apply to the body, wheels and attachments without using any of the 64 option slots. A selected livery replaces the base map on that material. Restoring stock brings the base map back. Vinyls blend over either map.
* Nitrous: `appearance.nos=true` accepts a `nos` minimum of 0 to 10 bottles. A `nitro` option with `bottles` sets that minimum when installed. It applies to the local vehicle at offline reset and refill. It preserves higher native levels.
* Garage: the visual shop uses `front_bumper`, `rear_bumper`, `skirt`, `spoiler`, `hood`, `roof` (Chop Top), `body_kit`, `exhaust` and `wheels`. The first row restores stock, followed by upgrades in declaration order. The donor's shop determines the available lists and row counts. Use `options` for additional script-only categories.
* In SDK 0.1.34, open the detail shop's **Vinyls > Style** list. **Modern** or **Fullbody** selects a `livery`. **Flames** or **Manufacturer** selects a `vinyls` overlay. The mechanical shop offers `nitro` under **Power > Nitrous**. Auto Upgrade cannot change a registered vehicle's donor parts.
* Highlight a row to preview it. Confirm with **OK** to save it and pay its `price` (integer 0 to 1,000,000, default 0). Back cancels the preview. Reinstalling the current option costs nothing.

#### Separate mesh handles

Load the meshes from your own mod folder in `main.lua`. Call `register_vehicle` once per car. The example reuses one centered wheel mesh at four axle positions. You can also include fixed wheels in the body and omit `wheels`.

```lua
local body = assert(mc3.world.load_mesh("models/body.mesh"))
local wheel = assert(mc3.world.load_mesh("models/wheel.mesh"))
local ok, reason = mc3.car.register_vehicle({
    id = "roadster",
    name = "Club Roadster",
    class = "Exotic",
    body_mesh = body,
    customization = "color",
    paint_material = 0,
    wheels = {
        { mesh = wheel, x = -0.7, y = 0.34, z = -1.2, radius = 0.34, steer = true },
        { mesh = wheel, x =  0.7, y = 0.34, z = -1.2, radius = 0.34, steer = true },
        { mesh = wheel, x = -0.7, y = 0.34, z =  1.2, radius = 0.34 },
        { mesh = wheel, x =  0.7, y = 0.34, z =  1.2, radius = 0.34 },
    },
})
if not ok then mc3.error(reason) end
```

`true` confirms registration. `nil, reason` reports a bad definition, duplicate identity, invalid mesh handle or registration limit. The loader resolves the following fields:

| Field | Meaning |
| --- | --- |
| `id`, `name` | Keep the folder name and `id` stable across updates. IDs allow 1–48 ASCII letters, digits, dots, underscores and hyphens. Use 1–48 printable ASCII characters for `name`, excluding `%`. The save nickname holds the first 12 characters. |
| `class`, `physics` | Choose `Tuner`, `Luxury`, `Exotic`, `SUV`, `Muscle`, `Chopper` or `SportBike`. The first eligible stock vehicle of that class supplies handling, performance and collision data. During supported offline custom rendering, the SDK suppresses its native model passes and draws the mod geometry. To pick a specific donor, set `physics` to a stock `vp_` key from the same class (up to 15 characters). |
| `body_mesh`, `offset_y` | Pass a mesh handle loaded by this mod. Use meters, X across, Y up and negative Z forward. Optional `offset_y` moves the body and wheels together by up to 5 meters in either direction. |
| `wheels` | Up to eight entries. Center each mesh on its axle. Give its local `x`, `y`, `z` within ±10 meters and `radius` from 0.05 to 3 meters. Set `steer = true` on the steering axle. Wheel rotation follows vehicle travel. |
| `customization`, `paint_material` | Default `"none"` disables shops. For body color only, use `"color"` and the zero-based material index from the body mesh. Use ASCII 1.10 meshes for multiple materials (up to 32). |
| `rider` | Optional rider attachment: `{mesh, x, y, z}` for mesh-backed vehicles, or `{groups, x, y, z}` for an OBJ vehicle's object/group names. Position is relative to the vehicle origin in meters. |
| `details` | Up to 16 mesh attachments for lamps or other visible pieces. Each has a unique `id`, a `mesh` or OBJ `groups`, optional local position, `state` (`always`, `headlights`, `tail_lights`, `brake_lights`, or `manual`), and optional emissive intensity from 0 to 4. Headlight and tail-light states follow the native headlight switch; brake lights follow native brake input. |
| `nitro_flames` | Optional list of up to 8 custom native exhaust/NOS/backfire flame emitters: `{x, y, z, dx?, dy?, dz?}` in vehicle-local meters (`±10`). Optional `dx, dy, dz` sets the local flame direction (default `0, 0, 1`, rear-facing). Pass `{}` to disable flames. |

Call `mc3.car.set_detail(vehicle_id, detail_id, enabled)` from a `tick` handler to change an attachment with `state = "manual"`. Call `mc3.car.set_detail_position(vehicle_id, detail_id, x, y, z)` to move any registered detail in vehicle-local meters. For a conventional exhaust detail named `"exhaust"`, `mc3.car.set_exhaust_position(vehicle_id, x, y, z)` is a shorter equivalent. Both position calls return `false` for another mod's vehicle, an unknown detail, or a coordinate outside ±10 meters.
`set_exhaust_position` repositions custom exhaust detail geometry. To move the native NOS, backfire, puff, and exhaust smoke particle emitters, pass `nitro_flames` at registration or call `mc3.car.set_nitro_flame_position(vehicle_id, x, y, z [, dx, dy, dz])`, `mc3.car.set_nitro_flame_positions(vehicle_id, { ... })` (0–8 entries; `{}` disables flames), or `mc3.car.reset_nitro_flames(vehicle_id)` to revert to the donor's emitter. Custom flame coordinates follow `offset_y`, road-contact alignment, and vehicle scale automatically. All vehicle mutators accept either the string `id` or the numeric session `vehicle_id` returned by `register_vehicle`.

```lua
local ok, reason = mc3.car.register_vehicle({
    id = "city-bike", name = "City Bike", class = "SportBike",
    obj = "models/city-bike.obj", units = 1,
    rider = {groups = "rider", x = 0, y = 0, z = 0},
    details = {
        {id = "exhaust", groups = "exhaust", state = "always"},
        {id = "headlamp", groups = "headlamp", state = "headlights", emission = 1.5},
        {id = "brake", groups = "brake_lamp", state = "brake_lights", emission = 1},
    },
})
assert(ok, reason)
assert(mc3.car.set_exhaust_position("city-bike", 0, 0, 1.2))
```

Each OBJ attachment group is removed from the body and drawn at its configured local offset. Mesh-based definitions use a `mesh` handle in place of `groups`. Rider and detail meshes follow the rendered vehicle pose and visual scale.

Use `mc3.car.set_component` to add a standalone OBJ to one of your registered cars, including cars with native mesh bodies. It returns `success, error`. Call it during setup. Reusing an id replaces that component; matching a registration detail id overrides that detail until `remove_component` restores it. A failed replacement keeps the previous component. Component materials and optional RGB color are independent from body paint.

```lua
if mc3.car.set_component then
    local ok, why = mc3.car.set_component("my_car", {
        id="left_headlamp", obj="lamps/headlamp.obj",
        x=-.7, y=.55, z=-2, yaw=0, scale=1,
        state="headlights", emission=1.2, color={1,.95,.85},
    })
    if not ok then mc3.error(why) end
end
```

`x/y/z` are local meters within ±10. `yaw/pitch/roll` are radians. `scale` is uniform, greater than 0 through 100. `units` and `axes` use the vehicle OBJ conventions. Components support the same five states as `details`; manual components default to `enabled=false`. Existing `set_detail` and `set_detail_position` also control components. Each car supports 16 total ids across details and components, and 16 distinct OBJ sources until unload. Removed source meshes stay cached until unload for in-flight draws. Components follow the car pose and visual scale. Lamps are visible emissive geometry; they do not project a beam onto the road. Older 0.1.34 builds may lack these functions, so check function availability.

Add `animation` inside `rider` for procedural bike-riding motion:

```lua
rider = {
    groups = "rider", x = 0, y = 0.6, z = 0.1,
    animation = { lean = 0.28, turn = 0.12, tuck = 0.10, brake = 0.15 },
}
```

`lean`, `turn`, and `brake` are maximum radians. `tuck` is the maximum forward/down shift in meters at 120 km/h. Steering drives lean and turn, speed scales lean and tuck, and the native brake input drives the forward pitch. This is rigid-mesh pose motion; the SDK does not skin or animate individual bones like the game's native rider system.

The `rider` field attaches geometry supplied by the mod to that vehicle. Native named rider selection uses the game's internal `RiderIdx` resource table, and the SDK does not expose a supported name-to-index mapping or setter. Do not guess numeric values for named riders. For a mod-specific rider, include its model in the mod and use the `rider` attachment.

The game asset map contains named rider model families such as CJ, Cop, Enzo, Gomez, Kioshi, Lil, Malik, Mary, Mike, Ron, and Vito, plus generic AI and city starter riders. Those resource families do not establish stable SDK selection IDs.

Enable the mod, restart and open the garage on a profile that owns at least one car. Select the added car from the owned list and exit to drive. Each car uses one of the 30 native slots. A full garage or missing physics model leaves the car pending. Check `mods/<folder>.log` and reenter the garage after freeing space. Up to 30 definitions can register across all mods.

The save stores a valid stock model and a marker after its name. Saving through the game preserves paint. Disabling or removing a mod clears its marked slots on profile load or garage entry. A sole remaining car falls back to its stock model. Sale, duplication, deletion and renaming are blocked for mod cars. Back up a profile before testing new car mods. Custom geometry is local to the garage and offline driving; online play, replays and failed mesh builds use stock rendering.

From a source checkout, run `MC3_TEST_CAR=/absolute/path/to/mod bash modsdk/tests/sdk_preview.sh` to test a single registered OBJ car. The host preview simulates an eligible donor and enough menu rows to exercise the declared shop options, verifies the owned slot and name, then previews, purchases, reloads and resets each category on a temporary profile. Check the actual donor's menu layout in the game.

### Vehicles, Bikes & Gameplay Multipliers (`mc3.car`)

SDK preview `0.1.6` scales the local player's car and wheels during offline driving. Physics, collision bounds and saves stay unchanged. Mods share one setting: the last successful call applies until reset, reload or shutdown. To support older SDKs, check `if mc3.car.set_scale then ... end`.

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.car.set_scale(x, y, z)` | `boolean` | Width, height and length multipliers. Clamps each to `0.01..100`. Rejects non-finite input without changing the current size. |
| `mc3.car.get_scale()` | `Vec3` | Current `{x, y, z}` multipliers. Each defaults to `1`. |
| `mc3.car.reset_scale()` | `void` | Returns all three multipliers to `1`. |
| `mc3.car.get_player_pos()` | `Vec3 \| nil` (`{x, y, z}`) | Current player vehicle world position, or `nil` when not driving. |
| `mc3.car.get_special_fill()` | `number \| nil` | Active Zone/Agro/Roar fill ratio (`0.0..1.0`), or `nil` when unavailable. |
| `mc3.car.set_special_fill(value)` | `boolean` | Sets special meter fill (`0.0..1.0`). Returns `true` if written. |
| `mc3.car.weight_transfer_held()` | `boolean` | Latest mapped Weight Transfer input during `tick`, including touch and automatic bike input. |
| `mc3.car.get_air_state()` | `table \| nil` | Offline driving ticks: `{vehicle_id, airborne, dt, up_y, rotation_x, rotation_y, rotation_z, nitro_active, steer, lean, spin_delta, flip_delta, roll_delta, air_time, hydraulics_installed, hydraulics_active, has_nos, is_bike, speed_kmh}`. `dt` and `air_time` are seconds. `up_y` is 1 when upright. `steer` and `lean` range from -1 to 1. |
| `mc3.car.control_air_rotation(scale, minimum_dps?)` | `"spin" \| "flip" \| nil` | SDK 1.3: hold Weight Transfer and steer left/right to spin or up/down to flip. Multiplies the larger of the native rate in that direction and the input-scaled minimum (360°/s at full input by default). Call once per offline tick. |
| `mc3.car.control_air_tricks(scale, minimum_dps?)` | `"roll" \| "flip" \| "roll+flip" \| nil` | SDK 1.4: hold Weight Transfer in the air and steer left/right for a barrel roll, up/down for a flip, or diagonally for both. Each axis activates at 0.15 deflection. |
| `mc3.car.scale_air_rotation(scale)` | `boolean` | Track one airborne tick. While Weight Transfer is held, multiply native rotation by `scale` (1–3). Next tick reports signed world-axis rotation in radians. |
| `mc3.car.control_ai_tricks()` | `void` | SDK 1.5: call every tick to let four-wheeled offline race opponents attempt a roll or flip on a fast upward jump. Each car can attempt one turn per jump. The call leaves player rewards unchanged. |
| `mc3.car.try_reward_boost()` | `boolean` | Start one free native nitro burst during offline driving. Retry later if busy or denied. Leaves bottles and upgrades unchanged. |
| `mc3.car.spin_airborne(degrees_per_second)` | `boolean` | Applies one offline airborne tick of yaw, clamped to ±1440°/s. |
| `mc3.car.add_nos(count)` | `integer` | Offline driving ticks: returns bottles actually granted, raising live capacity as needed up to 10 total. Leaves saved upgrades alone. |
| `mc3.car.refill_nos()` | `boolean` | Refills player vehicle Nitrous bottles back to equipped max capacity. |
| `mc3.car.set_detail(vehicle_id, detail_id, enabled)` | `boolean` | Changes a registered `state = "manual"` attachment for a vehicle owned by the calling mod. |
| `mc3.car.set_component(vehicle_id, component)` | `boolean, string \| nil` | Adds or replaces an independent OBJ component on this mod's registered car. |
| `mc3.car.remove_component(vehicle_id, component_id)` | `boolean` | Removes a component and restores an overridden registration detail. |
| `mc3.car.set_detail_position(vehicle_id, detail_id, x, y, z)` | `boolean` | Moves any registered detail in vehicle-local meters, clamped to ±10 meters per axis. |
| `mc3.car.set_exhaust_position(vehicle_id, x, y, z)` | `boolean` | Moves the registered detail with id `"exhaust"` in vehicle-local meters. |
| `mc3.car.set_bloom(vehicle_id, config?)` | `boolean` | Overrides bloom for one registered vehicle without affecting the world. Also configurable as `bloom = { power, threshold, intensity }` or `bloom = false` in `register_vehicle`. Setting `power = 0` disables emission and framebuffer bloom alpha writes for this car (`power` `0..4`, `threshold` `0..1`, `intensity` `0..4`). |
| `mc3.car.get_bloom(vehicle_id)` | `BloomState \| nil` | Returns `{ enabled, active, power, threshold, intensity }` for one registered vehicle, or `nil` if unknown. |
| `mc3.car.reset_bloom(vehicle_id)` | `boolean` | Clears any bloom override for one registered vehicle and restores default car rendering. |
| `mc3.car.is_bike()` | `boolean` | Returns `true` if the active player vehicle is a Chopper or Sport Bike. |
| `mc3.car.get_light_state()` | `table \| nil` | Returns `{headlights, tail_lights, brake_lights}` for the active vehicle during driving. `tail_lights` follows the native headlight state and `brake_lights` follows brake input. |
| `mc3.car.get_nos()` | `integer \| nil, integer \| nil` | Returns `(current_bottles, max_bottles)`, or `nil, nil` when unavailable. |
| `mc3.car.set_bike_nos_bonus(bonus)` | `void` | Grants permanent extra Nitro bottles (`0..10`) to all player motorcycles while enabled. |
| `mc3.car.set_special_recharge_mult(mult)` | `void` | Scales special ability recharge rate (clamped `0.1..5.0`). |
| `mc3.car.set_ai_ratio_mult(mult)` | `void` | Scales AI opponent pace multiplier (clamped `0.1..4.0`). |
| `mc3.car.set_rubberband_mult(mult)` | `void` | Scales AI rubberbanding strength (clamped `0.0..3.0`). |

Call `mc3.car.control_air_tricks(1.35, 360)` once per airborne tick for a full-stick minimum target of 486°/s on each active axis. The first active call to `control_air_tricks` or `control_air_rotation` takes precedence over the other function and `scale_air_rotation` for that tick.

Read `get_air_state()` every tick, including touchdown. `roll_delta`, `flip_delta` and `spin_delta` are signed angles in radians since the previous sample. Sum roll and flip separately for a combined trick. Reset jump tracking on `nil` or a change of `vehicle_id`.

---

### State-specific touch and gamepad controls (`mc3.controls`)

Set `"sdk_ver": "0.1.20"`. Define layouts when the script loads. Request the one you need in each offline gameplay `tick`. The first mod to request a layout owns it for that tick. Call `mc3.controls.use(nil)` to release it immediately for the next input poll. Skipping a tick, leaving gameplay, opening the map, pausing, a tick error or unloading the mod restores native controls. Online play, replays and race staging are excluded.

```lua
local walk = assert(mc3.controls.define({
    exclusive = true,
    actions = {
        {id="move", pad="left_stick", anchor="left", x=.24, y=.75, radius=.15},
        {id="look", pad="right_stick"},
        {id="run", pad="a", anchor="right", x=.18, y=.8, radius=.08}
    }
}))
mc3.on("tick", function()
    local s = mc3.player.cruise()
    if not s or not s.on_foot then return end
    local input = mc3.controls.use(walk)
    if not input then return end
    local speed = input.run and 5 or 2
    local yaw = s.yaw + input.dx * 3 + input.look.x * s.dt * 2.5
    mc3.player.move(input.move.y * speed, yaw, s.pitch, 3.5, input.move.x * speed)
end)
```

`exclusive=true` replaces driving buttons and captures controller 1. Pause and map remain available. The default is an overlay: custom buttons take their own touches and physical inputs still reach the game. A newly activated layout returns neutral values for its first tick. Button values are booleans, including short taps. Stick values are `{x,y}` on the unit disk, positive right and up. `dx` and `dy` report accumulated drag in screen heights, positive right and up. In exclusive mode you can drag anywhere outside the buttons.

SDK 0.1.30 adds `mc3.controls.capture(action, hidden?, latched?)`. Call it after `use` for a touch action. It returns `{down, pressed, released, dragged, pad, dx, dy}` or `nil` for an unavailable action. Touch press and release can both occur between ticks. `dragged` tracks travel of at least 0.012 screen heights from press through release. `dx,dy` are this tick's drag deltas, positive right and up. `pad` reports the physical control independently. A `drag=true` button retains its pointer outside the button and contributes to the layout's camera deltas. `hidden=true` disables touch hit testing and gives swipes to the camera in exclusive layouts. `latched=true` shows the pressed artwork. Both options last one tick.

In SDK 0.1.29, call `mc3.controls.indicate(action, icon, arrow?, angle?)` after `use` to change a touch button for one tick. Both icons must belong to the calling mod. `angle` is clockwise in radians from screen up. Omit `arrow` to change only the center icon. The arrow follows the rim so the action stays recognizable. The button's hit area stays fixed. Returns `true` on success or `nil` for an invalid handle or action. Controller sticks use radial dead zones of 8% on the left and 14% on the right.

| Action field | Meaning |
| --- | --- |
| `id` | Unique 1 to 24 character action name using letters, digits or underscores. `dx` and `dy` are reserved. |
| `pad` | `left_stick`, `right_stick`, `a`, `b`, `x`, `y`, `lb`, `rb`, `lt`, `rt`, `l3`, `r3`, `up`, `down`, `left`, `right`, `select` (Back, SDK 0.1.31). Omit for a touch-only button. |
| `x`, `y`, `anchor` | Center coordinates in `[0,1]` from the top left. With `anchor="left"` or `"right"`, `x` measures distance from that edge in screen heights. |
| `radius` | Touch radius in screen heights, `.035` to `.3`. Omit for a gamepad-only action. A stick binding with a radius creates a touch stick. |
| `icon`, `nub` | Optional handles from `mc3.controls.icon("icons/action.rgba")`. Supply 128×128 raw RGBA8 pixels in row order, 65,536 bytes per icon. `nub` is the movable part of a stick. |
| `drag` | Allow dragging while holding a button, e.g. to adjust aim. |
| `gesture` | SDK 0.1.24, touch-only button with a radius. Returns `{down,pressed,dx,dy}`. `pressed` includes a tap between ticks. Deltas are per tick in screen heights, positive right and up, and stay separate from camera drag. Incompatible with `drag` and `pad`. |
| `continuous` | SDK 0.1.24. Report the current button state without latching brief taps. Useful for hold-to-aim. Excludes sticks, `gesture` and `hold_ms`. |
| `consume` | In an overlay, `true` reserves this physical gamepad button for the action while other inputs reach the game. Requires a button binding, excludes sticks, and needs SDK 0.1.21. |
| `hold_ms` | Gamepad button, 100 to 5000 milliseconds (SDK 0.1.21). An ordinary overlay action passes a short press to the game on release. A hold activates the mod action at the threshold and keeps it down until release. Touches on the same action are immediate. Omit `consume` when using `hold_ms`. |
| `native` | SDK 0.1.31. Route a physical button to `"camera"` (overlay, immediate) or `"city_map"` (overlay or exclusive). Omit `consume` and `radius`. A city-map hold ignores short taps and opens the full map once per hold. |

For immediate Y exit with Select camera and a held D-pad Up map, use these overlay actions:

```lua
local driving = mc3.controls.define({actions={
    {id="exit", pad="y", consume=true, x=.5, y=.075, radius=.065},
    {id="camera", pad="select", native="camera"},
    {id="navigation", pad="up", native="city_map", hold_ms=450},
}})
```

For example, `{id="interact", pad="y", hold_ms=600, x=.5, y=.075, radius=.065}` keeps the normal Y tap and adds a long press and a top-center touch button. Check the action's rising edge for one-shot interactions. A layout switch, focus loss or pause cancels a pending hold.

Up to 24 actions per layout, 32 layouts and 32 icons across all loaded mods. Registration returns `nil` for invalid input or exhausted capacity. `use` returns `nil` if the profile is unavailable or another mod owns the tick.

For troubleshooting, set `verbose_logs = true` in `mc3dr.toml` before launch. Check `mods/<folder>.log` and `app_logs.txt` for Cruise activation checks, control changes and actor submission. `object_logs.txt` also includes INFO and OK records. `display_logs` controls the on-screen overlay separately.

### On-foot control in offline Career Cruise (`mc3.player`)

Set `"sdk_ver": "0.1.19"` in `metadata.json` for these APIs. Call `mc3.player.cruise()` inside `tick` to take control. The first caller owns the session and starts on foot at the local vehicle's position. Keep calling each tick, including while driving. Skipping a gameplay tick, leaving Cruise, reloading the mod, or a script error releases control. During pause or map navigation the call returns `nil` and keeps the session. Races, online sessions and replay playback are excluded.

```lua
local body = assert(mc3.actor.load("models/walker.m3a"))
mc3.on("tick", function()
    local s = mc3.player.cruise()
    if not s or not s.on_foot then return end
    local yaw = s.yaw + s.turn + s.steer * s.dt * 2.5
    local pitch = math.max(-1, math.min(1, s.pitch + s.tilt))
    local p = mc3.player.move(s.gas and 4 or 3 * s.forward, yaw, pitch)
    if p then mc3.actor.draw(body, 0, p.x, p.y, p.z, yaw) end
end)
```

The returned table contains `started` (first tick), `on_foot`, `traffic` (driving a hijacked traffic vehicle), `vehicle_class` (integer class ID, or -1 when unavailable), `x`, `y`, `z`, `dt` (seconds), `yaw`, `pitch`, `speed` (km/h), `nearest` (meters to traffic, 10000 if absent), and `contact_speed` (m/s of overlapping traffic while on foot). `steer` and `forward` range from -1 to 1. `turn` and `tilt` are the touch or right stick deltas in radians. `gas`, `brake`, `handbrake`, `look_back`, `camera`, and `flash` follow the player's bindings. While on foot, driving input is suppressed and pause and map remain available. Pass `cruise({mute_radio=true})` to silence native radio and custom-radio output while on foot; playback keeps its station clock and volume, and resumes when driving or when the session ends.

| Call | Behavior |
| --- | --- |
| `mc3.player.move(speed, yaw, pitch, cameraDistance?, strafe?, options?)` | Move once per tick. Forward and rightward speed are signed m/s (combined limit 12). `strafe` requires 0.1.20. Pitch is ±1.4 radians, camera distance is 1 to 12 m (default 3.5). SDK 0.1.28 also accepts 0 for first person and `options.zoom` for 1..12× magnification. Returns `{x,y,z,distance,airborne,aim_origin}` or `nil`. Zero yaw faces -Z and positive yaw turns toward +X. |
| `cruise().vehicle_hit` | SDK 0.1.27. On a new on-foot traffic impact, `{vx, vz, speed}` gives the car's measured horizontal world velocity and speed in m/s. The sweep includes cars that cross between ticks. The fastest hit wins. Repeated reads in one tick return the same impact. Continued overlap, parked vehicles and driving give `nil`. |
| `traffic(radius?, limit?)`, `pedestrians(radius?, limit?)` | Nearby NPCs in distance order, up to eight lists per claimed tick. Radius in meters defaults to 50 (0 exclusive to 150 inclusive), limit to 16. SDK 0.1.29 accepts 1..128 cars or 1..256 pedestrians (1..64 in 0.1.28). Invalid requests give `nil`. |
| `hold_traffic(id, seconds)` | Stop one NPC car for up to 30 seconds, or pass 0 to release it. Shares eight slots with the other stop calls. Returns `true` on success, `nil` for unavailable IDs, crash physics, a player-controlled car or a full pool. |
| `hold_pedestrian(id, seconds)` | SDK 0.1.29. Suspend a tracked pedestrian's movement for up to 30 seconds. Pass 0 to release. Returns `true` on success, `nil` for invalid IDs or durations. Use this while playing a knockdown and recovery animation. |
| `vehicle_bounds(id, width, length, bike?)` | SDK 0.1.29. Set half-width (0.4..2 m), half-length (0.75..5 m) and motorcycle clearance for a tracked car or the personal vehicle (ID 0). Affects SDK collision queries, entry and exit until tracking ends. Native driving physics stay unchanged. Returns `true` or `nil`. |
| `vehicle_profile(id, profile?)` | SDK 0.1.33. Read a copy, replace the driving profile, or pass explicit `nil` to clear it. Use a tracked traffic ID, `0` for the personal vehicle, or `"active"` while driving. |
| `world_to_screen(x,y,z)` | SDK 0.1.30. On foot, project a world point into viewport fractions `{x,y,depth}` with the current camera and zoom. Call after `move`. Returns `nil` if outside the view, behind the camera or before a perspective pass. Up to 128 points per tick. Use `trace` separately for visibility. |
| `personal_rider()` | SDK 0.1.30. On a personal motorcycle, hide the native rider for this tick and anchor `actor.draw` with `{attach=0}` to the bike at road level. The bike, wheels and physics stay native. Returns `true` or `nil`. |
| `replace_actor(id, model, frame?, yaw?, offsetY?, alignGround?, smoothingSeconds?, fromFrame?, blend?)` | Substitute an owned `actor.load` model for this tick while preserving native movement and collision. The default is frame 0 at the full native transform. A yaw in radians overrides orientation. Ground alignment probes the road for the first 129 requests and falls back to the native height. Vertical offset in meters, ±3, applies last. SDK 0.1.29 accepts ID 0 for the personal vehicle, allows 385 distinct replacements per tick separately from regular draws, and supports optional pedestrian position smoothing (0..0.25 s, default 0, suspended during holds). |
| `engine_sound(id, sample, gain?, rate?, pan?, one_shot?)` | Loop an owned `sfx.load` sample for this tick. Use 0 for the vehicle you are driving and a traffic ID for each of up to eight other engines. Gain 0..1, playback rate 0.25..4 and stereo pan -1..1 default to 1, 1, 0. The original Player Vehicle and SFX volume settings apply. Renewing the same sample retains playback position. Omitting it restores native sound. For ID 0 only, `one_shot=true` selects a separate voice which stops at the end of the sample. Renew it each tick until finished and omit it for a tick to rearm. Only a loop suppresses native audio. |
| `set_population(pedestrians?, cars?)` | SDK 0.1.27. Scale the current district spawn targets independently from 0 to 1. Each argument defaults to 1 (restore). Pedestrian counts round to whole people. Call once per tick after claiming Cruise to keep the scales active across game updates. Returns two booleans in argument order; `false` means that table is unavailable. Invalid scales, a second call or no claim give `nil`. |
| `move` option `heading` | SDK 0.1.26. On foot, the radar and city map use the player's position. Set `heading` to the actor's facing in radians (±2π) when the camera turns independently. Defaults to `yaw`. Driving restores the native vehicle marker. |
| `mc3.player.entry_preview()` | SDK 0.1.29. Preview the closest accessible vehicle less than 8 m away once per tick. Returns the same fields as `entry_target` except `token`, or `nil`. This leaves the current approach and the tick's selection attempt intact. |
| `mc3.player.entry_target(token?, lateral?, forward?)` | Start or refresh an approach. Returns `{token,kind,side,x,y,z,yaw,vehicle_yaw,vehicle_x,vehicle_y,vehicle_z,bike,distance,ready,id?}` or `nil`. `kind` is `"personal"` or `"traffic"`; `side` is `-1` left or `+1` right. `x,y,z` mark the next waypoint. `vehicle_x,vehicle_z` give the center for a direction indicator. `yaw` faces the door; `vehicle_yaw` follows the vehicle. Refresh with the token and optional lateral distance (0.49..2.5 m, at least half-width + 0.085) and forward offset (±2 m). Approaches expire after 16 seconds (8 before SDK 0.1.30), beyond 9 m, on obstruction or when traffic moves over 1.5 m, exceeds 1.8 m/s or crashes. |
| `mc3.player.enter(token?)` | Enter the targeted vehicle once `entry_target` reports `ready` and the target has aged at least 0.12 s. Returns `"personal"`, `"traffic"` or `nil`. The legacy boolean form `enter(true)` selects only the personal car and `enter(false)` selects the nearest accessible vehicle. A takeover uses the tracked vehicle's profile if present. The personal vehicle stays visible at its parked transform. |
| `mc3.player.exit(options?)` | Return to a clear spot beside or beyond either end of the vehicle. SDK 0.1.29 returns `true, {x,y,z,side,forward,yaw}` on success. `side` and `forward` are signed offsets in meters at the vehicle's heading `yaw`. SDK 0.1.33 adds `{bail=true}` and the departure pose below. Failure returns `nil`. One vehicle transition per tick. |
| `mc3.player.handling(top, accel, brake, drag, grip, loss)` | Apply custom handling once per tick while driving on the ground. `top` is km/h (18 to 504), `accel` 0.1 to 60 m/s², `brake` 0.1 to 40 m/s², `drag` 0 to 0.02, `grip` 0.05 to 3, and `loss` 0.05 to 1. Returns `true` or `nil` when unavailable, repeated, or invalid. |
| `mc3.player.ground_y(x, y, z, above, below)` | SDK 0.1.25. On foot, probe world ground between `y + above` and `y - below` within 100 m of the player. Both distances must be nonnegative and span up to 30 m. Returns the ground height or `nil`. Shares the 16-query budget with traces; preserves the last traffic hit. |
| `mc3.player.trace(yaw, pitch, range, radius?, originX?, originY?, originZ?)` | Trace from shoulder height (or an optional muzzle origin within 100 m of the player) against static geometry, the personal car and traffic, up to 500 m and 16 calls per tick. Radius expands the traffic bounds by 0 to 3 m. Returns `{x,y,z,distance,hit,vehicle}` including the endpoint on a miss, or `nil` on invalid input. A traffic hit also returns `target={id,x,y,z}` at the vehicle center. |
| `mc3.player.stop_traffic_near(x, y, z, radius, seconds)` | On foot, stop visible traffic within 12 m of a point (up to 100 m from the player) for up to 30 seconds. Returns the count stopped, or `nil` if unavailable. Uses one trace plus one per candidate from the 16 per tick budget. Up to eight vehicles can be held at once. |
| `mc3.player.stop_traffic(seconds)` | Stop the vehicle from the last successful traffic trace this tick, for up to 30 seconds. Up to eight simultaneous stops. Returns `true` or `nil`. |

In SDK 0.1.30 `cruise().animation_dt` gives the scaled frame duration before the simulation cap. Use `dt` for movement and `animation_dt` for timed clips. Entry previews and targets include `vehicle_y` alongside `vehicle_x` and `vehicle_z`.

`replace_actor` can blend from a fractional `fromFrame` to `frame` with `blend` from 0 to 1 (default 1). Positive smoothing on ambient traffic filters the road offset, position and orientation together. Attachments inherit the resulting pose. On success the second return value for smoothed traffic is `{x,y,z,yaw}`. Personal vehicles and controlled traffic follow the simulation directly. `traffic()` includes `visual_wheel` for the filtered wheel cycle. After smoothing, `jitter` gives the previous position correction in meters and `grounded` indicates a retained road offset. A new tracking ID resets the filter.

For example, `mc3.player.set_population(1, 0.5)` keeps pedestrian targets at their original levels and halves NPC car targets. Changes affect future spawning. They leave existing vehicles, pedestrians and saved settings alone. `mc3.player.set_population()` restores the targets. Ending the session also restores targets that the game has not since changed.

After `cruise()` succeeds, both lists return `{id,x,y,z,yaw,distance,speed,vx,vz}`. Distances are meters, velocities are m/s, and yaw is in radians. Query pedestrians every tick to track them. IDs survive lane changes and crash physics transitions. A tracking gap, model change, normal physics slot change, implausible travel or session end expires an ID. Never save IDs across sessions. Velocity is zero on the first observation.

Pedestrians also report `held` and an optional `vehicle_hit = {id,vx,vz,speed}` in 0.1.29. A sweep between observations reports the fastest vehicle entering the pedestrian's position. ID 0 means the personal vehicle. Continuing overlap does not retrigger the hit. Mods choose the speed threshold, direction, hold duration and animation.

SDK 0.1.30 adds temporary pedestrian tasks to the owning Cruise mod. `pedestrian_state(id)` returns `{id,x,y,z,yaw,vx,vz,speed,held,scripted,task,remaining}` and optional `look_yaw`, `event`, `native_state` and `native_reaction`. The last two are raw game codes. `pedestrians()` includes the same fields. Scripted pedestrians exist only in the session and need a replacement model each tick. All functions below are in `mc3.player` and return `nil` for unavailable actors or exhausted budgets.

| Call | Behavior |
| --- | --- |
| `pedestrian_path(id)` | Read the current native waypoint `{x,y,z,distance}` when the route belongs to this actor. Scripted actors have no route. |
| `pedestrian_task(id, task, seconds?, vx?, vz?)` | Pause the native update for `wait`, `talk`, `recover`, `handsup`, `cower` or move with `walk`, `avoid`, `flee` at a supplied velocity up to 8 m/s. Durations are positive and at most 30 seconds. Use `native` to cancel. A hold cancels the task. The mod supplies animation frames. Returns `true` on success. |
| `pedestrian_move(id, vx, vz)` | Take one collision and ground checked step at up to 8 m/s and replace the current task. Returns `true` if moved. |
| `pedestrian_blocked(id, dx, dz)` | Test a horizontal displacement up to 2 m against walls and stationary vehicles. Returns a boolean. Probes and steps share 64 operations per tick. |
| `pedestrian_look_at(id, x, z, seconds)` | Return the facing yaw and use it as the default replacement yaw for up to 30 seconds. Pass 0 to clear. |
| `pedestrian_event(kind, x, y, z, radius, id?)` | Deliver `aim`, `shot`, `blast`, `traffic` or `hijack` within 150 m, optionally to one ID. Returns the count. Read `event={kind,x,y,z}` for 0.35 s. Up to 16 events per tick. |
| `spawn_pedestrian(x, y, z, yaw)` | Place a scripted pedestrian on supported ground within 30 m. Returns a new ID. Up to 4 placements per tick, 16 scripted actors and 256 total. Actors expire beyond 150 m. |
| `remove_pedestrian(id)` | Release a scripted actor. Returns `true` on success. Native actors cannot be removed. |

Cars add `vehicle_class`, `wheel_phase` (0 to just below 1), `acceleration` (change in absolute lane speed in m/s²), `slowing`, `stopped` (under 0.1 m/s), `ai_stopped` (native stop flag), `crashing` (active crash physics), `held` (mod stop), `controlled`, `parked` (a hijacked car left behind) and `hit_player`. These signals can overlap. A speed decrease alone cannot identify a brake command or a particular obstacle. Use `vx,vz` to measure actual motion, especially during a crash.

`cruise().vehicle_hit.id`, `entry_target().id` and `trace().target.id` identify the corresponding traffic car. `cruise().traffic_id` tracks the controlled or parked car. While driving, `engine_rev` gives the normalized native rev input and `airborne` indicates that all wheels have lost ground contact, when available. Substitution and engine calls return `true` on success, `false` or `nil` on rejection. Both end automatically on claim loss or unload.

Pausing on foot keeps the last camera and world-space actors from the owning mod behind the menu. Screen draws, controls and engine overrides stop during pause. The city map, save screens and driving use their native views.

`cruise().zoom` reports the previous tick's magnification. Submit `move` each tick to retain zoom. Entering a vehicle or releasing the session restores 1×. For centered aiming, trace from `move().aim_origin` and account for obstructions between the eye and muzzle.

SDK 0.1.21 adds the optional movement table and `airborne` result. Pass `jump=true` for one tick at takeoff, then keep calling `move` each tick through landing, even at zero speed. `crouch=true` lowers the camera and trace origin while grounded. `look_back=true` reverses the view and preserves movement direction. The returned position includes jump height. `distance` measures travel along the ground. Supply the corresponding actor animations from your mod.

SDK 0.1.22 adds `entry_target`/token entry so mods can walk to the chosen car door before entering, `handling` for data-driven vehicle physics, `vehicle_class`, `cruise({mute_radio=true})`, and optional muzzle origins for `trace`. While on foot the personal car remains at its parked transform; while driving another traffic vehicle it is still drawn at that saved parked transform instead of disappearing.

In SDK 0.1.23, `move` returns `aim_origin={x,y,z}` on the forward camera's center line. Trace from that point using the movement yaw and pitch to pick a target, then check the path from the actor to the target for obstructions. The `target` field on traffic hits and `stop_traffic_near` also require 0.1.23.

Movement follows slopes, checks for support on both sides of road seams and slides along walls and parked vehicles. With verbose logs enabled, `player.move` records requested and actual displacement and the blocking surface at most once every two seconds. `player.camera` reports use of the on-foot matrix by the city and player view passes.

### Cruise vehicle profiles and dismounts (SDK 0.1.33)

After `mc3.player.cruise()` succeeds, the session owner can assign handling to a traffic ID, the personal vehicle (`0`), or the vehicle being driven (`"active"`). The active selector returns `nil` on foot. A traffic profile follows its tracked ID through parking and re-entry. Losing that ID or ending Cruise clears it. The garage record and its upgrades stay intact.

```lua
local p = mc3.player
-- In a claimed tick, after selecting a traffic record from p.traffic():
if not car.profiled then
    p.vehicle_profile(car.id, {vehicle_class=1, top=180, accel=5, brake=9,
        drag=.0013, grip=.8, loss=.75, steering=35, wheelbase=3.2,
        half_width=1.2, half_length=2.8, traffic_speed=65})
end
-- Later, while driving it:
local h = p.vehicle_profile("active")
if h then
    h.top = 190
    p.vehicle_profile("active", h)
end
```

The one-argument form reads a copy or returns `nil`. Writes replace the complete profile and return `true` on success. Invalid values leave the previous profile intact. Pass `vehicle_profile(id, nil)` to restore the default bounds and native controls. Use `handling()` only on vehicles without profiles.

* Required: `vehicle_class` (0 Tuner, 1 Luxury, 2 Exotic, 3 SUV/Truck, 4 Muscle, 5 Chopper, 6 Sport Bike, 9 Police Car, 10 Police Bike), `top` (18..504 km/h), `accel` (0.1..60 m/s²), `brake` (0.1..40 m/s²), `drag` (0..0.02), `grip` (0.05..3) and `loss` (0.05..1, grip multiplier while sliding).
* Optional: `half_width` (0.4..2 m), `half_length` (0.75..5 m), `wheelbase` (0.75 m to twice `half_length`, default 1.2 times `half_length`), `steering` (5..65 degrees, default 35). `traffic_speed` limits NPC lane speed in km/h up to `top`. Zero disables it. Native AI still handles traffic lights, stops and routing.
* A profile controls grounded acceleration, reverse, braking, drag, lateral grip and steering. The native body still supplies collision geometry, mass, suspension, wheel contacts and airborne physics. Dimensions affect SDK queries, entry and exit. `traffic()` reports `native_class`, effective `vehicle_class`, `bike` and `profiled`.
* `cruise()` reports `personal_class` separately from `vehicle_class` (driven vehicle, personal on foot), `bike`, `profiled` and `weight_transfer`. While driving, `forward_speed` is signed m/s; `speed` is km/h. `vehicle_pitch` is positive nose up and `vehicle_roll` positive right, both in radians. For a two-wheel simulation, `wheelie` and `stoppie` use single-wheel contact and pitch. `personal_rider()` attachments follow the live model at render time.
* `exit({bail=true})` searches up to 6 m below the vehicle for a safe landing. On success the landing table includes the departure anchor `vehicle_x`, `vehicle_y`, `vehicle_z`, `vehicle_pitch`, `vehicle_roll` and `carry`. Use this pose to start a dismount. When `carry` is true, pass `{carry=true}` in `move` options during the slide. The SDK adds decaying horizontal vehicle velocity (up to 70 m/s) for up to 0.75 seconds on the animation clock, checking collisions along the path. A blocked step or skipping carry ends it. The normal movement input limit stays at 12 m/s.

### Animated actors and sound effects (`mc3.actor`, `mc3.sfx`)

SDK 0.1.33 adds `roll` to `actor.draw` options. Positive radians tilt right around the local forward axis. `pitch` and `roll` are relative to the parent pose for attachments.

Attached actors also accept `pitch_follow` and `roll_follow` from 0 to 1 (default 1). Set `pitch_follow=.55, roll_follow=.9` for a bike rider who balances against the bike's tilt. These options adjust orientation while the seat position follows the full parent transform, including live render poses. Zero keeps that orientation axis level; one inherits all tilt. Non-default values require `attach`. Blend your riding animation from the current `vehicle_pitch` and weight-transfer input, and release it when the bike levels out; the wheelie flag alone should not latch a full stunt pose.

Load files once using paths relative to the mod folder. Each loader returns an integer handle scoped to the calling mod, or `nil` on failure. Reloading clears all handles. Limits below are shared across loaded mods.

* SDK 0.1.25: `mc3.actor.sprites(id, yaw, pitch, additive, values)` draws up to 512 camera-facing quads in one of the 32 draw slots, using the full texture of an actor model owned by this mod. Supply camera yaw and pitch in radians and a flat array repeating `x, y, z, width, height, rotation, argb`. Positions and dimensions are world units, dimensions are positive up to 100, rotation is in radians, and the color is an unsigned `0xAARRGGBB` texture multiplier. The whole batch is rejected and returns `false` for invalid values or when out of draw slots. Submit during a gameplay tick.
* `mc3.actor.load(path)` reads `.m3a` models. `mc3.actor.draw(id, frame, x, y, z, yaw?, scale?, options?)` submits one draw for this tick and returns a boolean. Frames start at 0 and fractional values interpolate. Yaw defaults to 0, scale to 1 (positive, up to 100). Submit up to 32 draws per tick. SDK 0.1.29 supports up to 128 models, 112 MiB of model files and 20 MiB of textures. It counts up to 130 attachments separately. `{attach=0}` attaches to the personal vehicle replacement.
* SDK 0.1.23 accepts `{from_frame=12.5, blend=0.25}` to interpolate a quarter of the way from frame 12.5 to `frame`. Both poses must belong to this model. `pitch` rotates around local X in radians, positive to tilt the nose up. `opacity` (0 to 1) enables texture alpha and disables depth writes. Use `additive=true` for light effects. Draw opaque actors first and translucent surfaces from far to near.
* SDK 0.1.30: `{tint=0xRRGGBB}` multiplies the texture and vertex colors. Use `opacity` for alpha.
* SDK 0.1.28: `{attach=id}` draws in the local coordinates of a successful `replace_actor` by this mod earlier in the same tick, including any ground alignment. Solid attachments render before an `M3A2` parent so its windows can blend over occupants. `{screen=true}` draws the model's XY plane without depth tests or writes. Position the origin in viewport fractions from the top left (`.5,.5` centers it), use positive local Y for up and scale in screen heights. Z and pitch are ignored. Submit overlays last. The two options are mutually exclusive.
* M3A files use little-endian fields. Start with ASCII `M3A1` and four `uint32` counts: vertices (1..65535), triangle indices (multiple of 3, up to 196608), frames (1..1024), and square texture width (power of two up to 1024). Follow with zero-based `uint16` indices, one `float32` UV pair per vertex, then one signed `int16` XYZ triple per vertex for each frame in order (4096 units per meter, Y up). End with the row-major BGRA8 texture.
* `M3A2` uses the same layout with one additional BGRA8 color per vertex between UVs and positions. Colors multiply the texture. Put translucent faces after opaque ones since depth writes stay enabled for solid models.
* `mc3.sfx.load(path)` reads headerless mono `.pcm` samples at 48 kHz, signed 16-bit little-endian. Up to 10 seconds per sample, 512 samples and 48 MiB total in 0.1.29. `mc3.sfx.play(id, gain?, channel?)` returns whether playback started. Gain defaults to 1 (positive, up to 1). Channel 0 mixes freely. Channels 1..16 replace the previous sound on the same channel for that mod. The mixer supports 16 simultaneous sounds plus the dedicated engine loops.

### Native 3D World Objects & Probes (`mc3.world`)

City ID constants: `0 = "San Diego"`, `1 = "Atlanta"`, `2 = "Detroit"`, `3 = "Tokyo"`, `-1 = all cities`.

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.world.city_id()` | `integer \| nil` | Active loaded city ID (`0..3`), or `nil`. |
| `mc3.world.city_name()` | `string` | Active city name (`"San Diego"`, `"Atlanta"`, `"Detroit"`, `"Tokyo"`, or `""`). |
| `mc3.world.in_gameplay()` | `boolean` | `true` when actively driving (excludes pause menu, City Map, save screen, FMV). |
| `mc3.world.load_mesh(rel_path)` | `integer \| nil` | Loads a native MC3 `.mesh` (ASCII `1.10` or binary `2.00`/`2.1x`) or auto-converts `.obj` + `.mtl` -> `.mesh` and returns `mesh_id`. |
| `mc3.world.load_obj(rel_path)` | `integer \| nil` | Compatibility alias for `mc3.world.load_mesh(rel_path)`. |
| `mc3.world.spawn_mesh(mesh_id, x, y, z, scale?, spin_speed?, bob_amp?, city_id?)` | `integer \| nil` | Spawns an animated 3D `modModel` instance at `(x, y, z)`. `spin_speed` is rad/s around Y, `bob_amp` is vertical sine amplitude in meters, `city_id` filters visibility (`-1` for all). Returns `instance_id`. |
| `mc3.world.spawn_mesh_scaled(mesh_id, x, y, z, sx, sy, sz, spin_speed?, bob_amp?, city_id?)` | `integer \| nil` | Spawns with independent local-axis scales. Clamps each finite factor to `0.01..100` and rejects non-finite scales. |
| `mc3.world.set_mesh_scale(instance_id, sx, sy, sz)` | `boolean` | Resizes one existing instance with the same limits. Returns `false` for invalid scales or an unknown instance. |
| `mc3.world.set_mesh_pos(instance_id, x, y, z)` | `boolean` | Moves an active spawned instance. |
| `mc3.world.set_mesh_visible(instance_id, visible)` | `boolean` | Shows or hides a spawned instance without removing it. |
| `mc3.world.remove_mesh(instance_id)` | `boolean` | Destroys a spawned instance. |
| `mc3.world.clear_meshes()` | `void` | Removes all spawned instances and releases queued GPU models. |
| `mc3.world.snap_ground(x, z, top_y?, bot_y?)` | `number \| nil` | Raycasts/probes static road collision height between `top_y` (default `50.0`) and `bot_y` (default `-20.0`). Call inside `tick` during gameplay. |
| `mc3.world.get_flare_positions()` | `Vec3[]` | Returns array of `{x, y, z}` positions for active race flares in the current city. |
| `mc3.world.spawn_pickup_fx(x, y, z, ground_y?)` | `boolean` | Spawns MC3's native 500-particle collectible pickup burst at `(x, y, z)`. |

---

### Bounds-Checked Guest Xbox Memory (`mc3.mem`)

Every read/write verifies committed Xbox virtual address bounds (`canAccess`) and rejects unmapped pages safely.

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.mem.read_u8(va)` | `integer \| nil` | Reads an unsigned 8-bit integer at Xbox virtual address `va`. |
| `mc3.mem.read_u32(va)` | `integer \| nil` | Reads an unsigned 32-bit integer at Xbox virtual address `va`. |
| `mc3.mem.read_f32(va)` | `number \| nil` | Reads a 32-bit IEEE float at Xbox virtual address `va`. |
| `mc3.mem.write_u8(va, val)` | `boolean` | Writes a `0..255` byte to `va`. |
| `mc3.mem.write_u32(va, val)` | `boolean` | Writes a 32-bit unsigned integer to `va`. |
| `mc3.mem.write_f32(va, val)` | `boolean` | Writes a finite 32-bit float to `va`. |

---

### Custom Radio (`mc3.radio`)

Stream your own soundtrack folders (`.mp3`, `.m4a`, `.aac`, `.ogg`, `.opus`, `.flac`, `.wav`) mixed directly into the game's audio engine, with optional native soundtrack muting, HUD Now-Playing banners, and in-game track-skip interception (`RadioNext` / `RadioPrev`).

Since SDK 0.1.23, **Audio Options > Music Volume** controls playback. Omit `volume` to follow the slider directly. `state().volume` reports the station gain before the slider is applied. At zero volume the track keeps advancing.

| Method | Return Type | Description |
| :--- | :--- | :--- |
| `mc3.radio.set_folder(path, opts?)` | `integer \| nil, string \| nil` | Loads tracks from a mod-relative or absolute folder path; `opts` accepts `station`, `shuffle`, `volume` (`0..1`, default 1), `mute_native`, `hud_banner`, `intercept_controls`, `autoplay`, `recursive`. |
| `mc3.radio.clear_tracks()` | `void` | Stops playback and clears the current playlist. |
| `mc3.radio.add_track(path, title?)` | `boolean, string \| nil` | Appends a single audio file (mod-relative or absolute path). |
| `mc3.radio.play(index?)` | `boolean` | Plays track `index` (1-based) or resumes/starts track 1. |
| `mc3.radio.pause()` / `resume()` / `stop()` | `void` | Pauses, resumes, or stops playback. |
| `mc3.radio.next()` / `prev()` | `boolean` | Advances to the next (or shuffled) / previous track. |
| `mc3.radio.set_station_name(name)` | `void` | Updates the station title displayed in HUD banners. |
| `mc3.radio.set_shuffle(enabled)` | `void` | Toggles shuffled advance order. |
| `mc3.radio.set_volume(volume)` | `void` | Sets station gain (`0.0` to `1.0`). |
| `mc3.radio.set_mute_native(enabled)` | `void` | Mutes or unmutes MC3's stock radio soundtrack while Custom Radio plays. |
| `mc3.radio.set_hud_banner(enabled)` | `void` | Enables/disables the HUD Now-Playing banner on track changes. |
| `mc3.radio.set_intercept_controls(enabled)` | `void` | Intercepts in-game radio next/previous touch swipes & controller bindings during gameplay. |
| `mc3.radio.state()` | `RadioState` | Returns playback state, active station, current track title/index/elapsed seconds, and options. |
| `mc3.radio.tracks()` | `RadioTrackInfo[]` | Returns loaded `{ index, title, path }` entries. |

---

## Asset Overrides (`override/`)

Any file placed inside `<mod>/override/` replaces matching `D:\` Xbox disc reads case-insensitively at runtime:

```text
my-mod/
├── metadata.json
└── override/
    └── tune/
        └── city/
            └── tokyo.dat
```

Save partitions (`U:\`, `T:\`, `Z:\`) and core system binaries are never overridden.

---

## Minimal Lua Examples

### 1. Main Menu Greeting + Action

```lua
mc3.on("init", function()
    mc3.log("Initialized " .. mc3.mod.name() .. " v" .. mc3.mod.version())
end)

mc3.menu.add_button("Quick Nitro Fill", function()
    if mc3.car.refill_nos() then
        mc3.ui.toast("NOS refilled!")
    else
        mc3.ui.dialog(mc3.mod.name(), "Enter free roam or a race first.")
    end
end)
```

### 2. Native `.mesh` Collectible Spawner (`extra-collectibles`)

```lua
local CITY_TOKYO = 3
local mesh_id = mc3.world.load_mesh("collectibles.mesh")
local spawned = false

mc3.on("tick", function()
    if not mc3.world.in_gameplay() or mc3.world.city_id() ~= CITY_TOKYO then
        return
    end
    if not spawned and mesh_id then
        local gy = mc3.world.snap_ground(-185.0, 120.0, 24.0, -20.0) or 1.0
        mc3.world.spawn_mesh(mesh_id, -185.0, gy + 1.15, 120.0, 1.15, 2.0, 0.14, CITY_TOKYO)
        spawned = true
    end
end)
```

---

## Sandbox & Safety

Each mod executes inside an isolated Lua 5.4 environment with `math`, `string`, `table`, `utf8`, `pcall`, `xpcall`, `pairs`, `ipairs`, `tonumber`, `tostring`, and mod-scoped `require()`. Operating-system/FFI libraries (`os`, `io`, `package`, `debug`) are stripped, path traversal (`..`, Windows/Unix drive roots) is rejected across `mc3.mod.read_file` and `mc3.world.load_mesh`, and every script hook is guarded by an instruction-count budget so a faulty script cannot freeze the game.
