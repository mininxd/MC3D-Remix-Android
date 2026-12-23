---
title: MCDK modding SDK
description: Write Lua or TypeScript mods, add native 3D objects, and package them for MC3D Remix on Android.
section: sdk
---

MCDK gives a mod access to lifecycle events, native menus and UI, vehicles, world objects, mod-local files, and asset overrides. Its command is **`mcdk`**, also available as **`mc3dk`**. Mods run inside the game’s **Lua 5.4** environment.

You can write Lua directly or use **TypeScriptToLua**. TypeScript is compiled ahead of time into `main.lua`; the Android runtime does not execute JavaScript.

## Install MCDK

Run this one-line installer from GitHub:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash
```

This downloads and executes the project’s installer. No Git clone is required. Read the [installation guide](/docs/installation) for supported systems, PATH setup, updates, and the optional download-before-running method.

## Start with a working mod

1. [Install the SDK](/docs/installation), with no Git clone or manual Python setup on supported systems.
2. [Create your first mod](/docs/first-mod), then package and import it.
3. Learn the [lifecycle and sandbox](/docs/lifecycle) before adding gameplay logic.

Once the CLI is installed, the shortest Lua workflow is:

```bash
mcdk init "My Mod" --lua --folder my-mod --author "Your Name" -y
mcdk build my-mod -o dist/my-mod.zip
```

Import the resulting ZIP through **MC3DR Mods** on your Android device. No example mods are bundled inside the APK.

## What a mod contains

```text
my-mod/
  metadata.json
  main.lua
  icon.png          (optional)
  override/         (optional asset replacements)
```

The [manifest](/docs/manifest) supplies the name, description, author, version, entry script, and optional load order. Additional scripts and mesh assets stay inside the same mod folder.

## Choose your language

| Language | Authoring | Android runtime |
| --- | --- | --- |
| [Lua](/docs/lua) | Edit `main.lua`; use LuaLS definitions for completion. | Embedded Lua 5.4. |
| [TypeScript](/docs/typescript) | Edit `main.ts`; compile with TypeScriptToLua during packaging. | The generated `main.lua`, not JavaScript. |

Both languages use the same [`mc3` API](/docs/api).

## Find the right reference

- [CLI commands](/docs/cli): scaffold, convert assets, validate, and package.
- [Native meshes](/docs/assets/meshes): convert `.obj` + `.mtl` and spawn 3D objects.
- [Asset overrides](/docs/assets/overrides): replace matching disc-file reads.
- [Runtime API](/docs/api): signatures, return values, and documented limits.
- [Examples](/docs/examples): the repository’s Hello World and collectible mods.
- [Debugging](/docs/debugging): build warnings, logs, and unavailable gameplay objects.

## Match the installed release

This manual follows the SDK shipped in the repository. An older APK may expose a different API. Use `mc3.version` for diagnostics and keep your SDK definitions aligned with the Android release you are targeting.
