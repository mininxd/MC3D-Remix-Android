---
title: Mod manifest
description: The metadata.json fields, entry-script paths, load order, and optional mod icon.
section: sdk
---

## metadata.json

Place a JSON object named `metadata.json` at the root of the mod folder. This example contains all documented fields:

```json
{
  "mod_name": "My Mod",
  "description": "A menu greeting for MC3D Remix.",
  "author": "Your Name",
  "version": "1.0.0",
  "entry": "main.lua",
  "load_order": 100
}
```

Replace the example name, description, and author before publishing your own package.

## Required fields

| Field | Type | Meaning |
| --- | --- | --- |
| `mod_name` | Non-empty string | Display name in the mod manager. |
| `description` | Non-empty string | Short explanation of the mod. |
| `author` | Non-empty string | Creator attribution. |
| `version` | Non-empty string | Release version; use a semantic version such as `1.0.0`. |

The validator checks that these are non-empty strings. It does not enforce semantic-version formatting.

## Optional fields

| Field | Type | Default | Meaning |
| --- | --- | --- | --- |
| `entry` | String | `main.lua` | Lua entry script, relative to the mod folder. |
| `load_order` | Number | `100` | Ascending scan order; higher values win `override/` file conflicts. |

The entry must be a safe relative path, not an absolute path or a path containing `..`. The documented entry-script limit is **512 KiB**; the manifest validator accepts manifests up to **256 KiB**.

TypeScript mods also use `"entry": "main.lua"`. `mcdk build` creates that Lua file from `main.ts` before packaging.

## Folder layout and icon

```text
my-mod/
  metadata.json
  main.lua
  icon.png
  helpers.lua
  model.mesh
  override/
```

`icon.png` is optional. If present, the CLI checks its PNG signature. The icon is your own asset; the scaffold does not require you to create one to build a working mod.

An override-only mod can contain a manifest and files under `override/` without a Lua entry script. A folder with neither an entry script nor override files produces a validation warning because it does nothing.

## Archive layout

By default, `mcdk build` places the mod folder inside the ZIP. `--flat` puts `metadata.json` directly at the archive root; `--folder-name` changes the enclosing folder name. See [build options](/docs/cli#build).
