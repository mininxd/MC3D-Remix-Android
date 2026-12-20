# MC3D Remix Android — Modding SDK

MC3D Remix Android ships with a built-in Modding SDK that lets you add Main Menu buttons, tweak gameplay/car parameters, and override game assets (cars, textures, tuning, UI, audio, and other `D:` disc files) without modifying the APK or original ISO.

## Folder Structure

All mods live inside `mc3dr/mods/` on device storage (`/storage/emulated/0/mc3dr/mods/` or `/sdcard/mc3dr/mods/`):

```text
mc3dr/
└── mods/
    └── hello world/               # One folder per mod (spaces are allowed)
        ├── mod_data.json          # Required manifest
        ├── icon.png               # Optional mod icon shown in Advanced Options → Mods
        ├── .disabled              # Optional marker created when toggled off in UI
        └── override/              # Optional asset overrides mapped to D:\ (CD-ROM)
            └── ...                # Mirrors the relative paths inside the game disc
```

> Folders starting with `.` are ignored. Each mod folder **must** contain a valid `mod_data.json` file (max 256 KiB). No mods are pre-installed in the APK.

## Quick Start: Installing & Managing Mods In-Game

1. Open **Advanced Options** from the **Main Menu**.
2. The **Mods** tab opens by default and lists every detected folder in `mc3dr/mods/`.
3. Tap **Install Mod (.zip)** to pick a mod `.zip` archive from storage.
   - Both flat archives (`mod_data.json` at the zip root) and single-folder archives (`<mod name>/mod_data.json`) are supported.
   - Path traversal (`..`, absolute paths) and macOS metadata (`__MACOSX/`, `.DS_Store`) are safely skipped/blocked.
   - You can also extract a mod folder manually to `mc3dr/mods/<mod name>/`.
4. Toggle any mod on or off with the switch. Turning a mod off creates a `.disabled` marker inside that mod's folder so your files remain untouched.
5. Tap **Rescan Mods Folder** after adding or editing files on storage.
6. Tap **Apply & Restart** to reload Main Menu buttons, `car_tweaks`, and `override/` assets cleanly.

### Optional Mod Icon (`icon.png`)

Place an `icon.png` file directly beside `mod_data.json` inside `mc3dr/mods/<mod name>/icon.png`. When present, **Advanced Options → Mods** displays it automatically beside the mod title (scaled cleanly to avoid extra memory usage; square images such as `128×128` or `256×256` look best).

## `mod_data.json` Reference

Every mod requires the four core metadata fields:

```json
{
  "mod_name": "Hello World",
  "description": "Sample test mod that adds a Hello World button to the Main Menu.",
  "author": "MC3DR Team",
  "version": "1.0.0"
}
```

### Field Reference

| Field | Type | Required | Default | Notes |
| --- | --- | --- | --- | --- |
| `mod_name` | string | Yes | Folder name | Display name shown in **Advanced Options → Mods**. |
| `description` | string | Yes | `""` | Short summary displayed under the mod title. |
| `author` | string | Yes | `"Unknown"` | Mod author name. |
| `version` | string | Yes | `"1.0.0"` | Mod version string (e.g. `"1.0.0"`). |
| `load_order` | number | No | `100` | Ascending scan order. **Higher numbers override lower numbers** when two mods replace the same file path. |
| `main_menu_buttons` | array | No | `[]` | Adds up to **4 buttons per mod** (**16 total** across all enabled mods) right after **Advanced Options** on the Main Menu. |
| `car_tweaks` | object | No | inactive | Multiplies global vehicle/race parameters (multipliers stack multiplicatively across enabled mods). |

### `main_menu_buttons` Entries

Each item in `main_menu_buttons` accepts:

| Key | Type | Required | Default | Notes |
| --- | --- | --- | --- | --- |
| `label` | string | Yes | — | Text shown on the Main Menu button. |
| `title` | string | No | `label` | Dialog title shown when the button is pressed. |
| `message` | string | No | `description` or `mod_name` | Dialog body text shown when the button is pressed. |

Example (`mods/hello world/mod_data.json`):

```json
{
  "mod_name": "Hello World",
  "description": "Sample test mod that adds a Hello World button to the Main Menu.",
  "author": "MC3DR Team",
  "version": "1.0.0",
  "main_menu_buttons": [
    {
      "label": "Hello World",
      "title": "Hello World",
      "message": "Hello from mc3dr/mods/hello world! The Modding SDK is working."
    }
  ]
}
```

### `car_tweaks` Multipliers

Use `car_tweaks` to adjust vehicle special recharge rate and race AI scaling:

| Key | Type | Default | Clamped Range | Effect |
| --- | --- | --- | --- | --- |
| `special_recharge_mult` | number | `1.0` | `0.1` – `5.0` | Scales special meter recharge speed (higher = faster recharge). |
| `ai_ratio_mult` | number | `1.0` | `0.1` – `4.0` | Scales AI difficulty speed ratio (lower = easier, higher = harder). |
| `rubberband_mult` | number | `1.0` | `0.0` – `3.0` | Scales AI rubberbanding (`0.0` disables extra catch-up). |

Example:

```json
{
  "mod_name": "Arcade Drift Tweaks",
  "description": "Faster special recharge and lighter AI catch-up.",
  "author": "Your Name",
  "version": "1.0.0",
  "load_order": 150,
  "car_tweaks": {
    "special_recharge_mult": 1.35,
    "ai_ratio_mult": 1.0,
    "rubberband_mult": 0.65
  }
}
```

## Replacing Cars & Game Assets (`override/`)

Any regular file placed under `mc3dr/mods/<mod name>/override/` transparently overrides the matching path on the game disc (`D:\` / `\DEVICE\CDROM0`) without modifying your original ISO or extracted game files.

- Path matching is **case-insensitive** and normalizes `\` / `/`.
- Save partitions (`E:`, `C:`, `X:`, `Y:`, `Z:`) are **never** overridden by mods, keeping save data safe.
- When multiple enabled mods override the same relative path, the mod with the **higher `load_order`** wins (ties break alphabetically by `mod_name`, later wins).

### Example: Overriding a Game File

```text
mc3dr/mods/my custom car mod/
├── mod_data.json
└── override/
    └── assets/
        └── cars/
            └── <target_file>
```

The exact relative path under `override/` must match the path inside your extracted Midnight Club 3: DUB Edition Remix game files (note that packed archives such as `assets_x.dat` must match the archive path if replacing packed data).

## Creating Your Own Mod

1. Create a folder in `mc3dr/mods/<your mod name>/`.
2. Add `mod_data.json` with `mod_name`, `description`, `author`, and `version`.
3. Optionally add:
   - `main_menu_buttons` to expose buttons on the Main Menu.
   - `car_tweaks` to adjust vehicle special recharge / AI scaling.
   - `override/` to replace disc files (cars, textures, tuning, UI, audio).
4. Launch the game, open **Advanced Options → Mods**, confirm your mod is listed and enabled, then tap **Apply & Restart** if you changed active mods.

## Troubleshooting

- **Mod does not appear in the Mods tab**: Verify the file is named exactly `mod_data.json`, is valid JSON (no trailing commas or comments), is smaller than 256 KiB, and sits directly inside `mc3dr/mods/<folder>/` (not nested an extra folder deep).
- **Main Menu button did not appear after adding/toggling**: Tap **Apply & Restart** inside **Advanced Options → Mods**. Only the first 4 buttons per mod and 16 buttons total across all enabled mods are injected.
- **Asset override not taking effect**: Double-check the relative path under `override/` matches the game disc path and that no higher `load_order` mod overrides the same file.
- **Icon not showing**: Make sure the file is named exactly `icon.png` (lowercase) directly inside `mc3dr/mods/<mod name>/`.
- **Zip import rejected**: Ensure `mod_data.json` is valid JSON either at the root of the `.zip` or inside a single top-level folder (`<mod name>/mod_data.json`).
