---
title: Your first mod
description: Scaffold a Lua mod, add a Main Menu button, and package a ZIP for the Android mod manager.
section: sdk
---

This walkthrough creates a small menu greeting. It does not change game data or require the player to be driving.

## Scaffold the project

After [installing the CLI](/docs/installation), run:

```bash
mcdk init "My First Mod" --lua --folder my-first-mod --author "Your Name" -y
```

`--folder` makes the output directory explicit. Without it, the CLI derives a lowercase folder name from the display name and preserves spaces.

```text
my-first-mod/
  metadata.json
  main.lua
  override/
```

## Check the manifest

Open `my-first-mod/metadata.json`. The scaffold writes the required fields and points the runtime at `main.lua`:

```json
{
  "mod_name": "My First Mod",
  "description": "A custom mod for MC3D Remix Android.",
  "author": "Your Name",
  "version": "1.0.0",
  "entry": "main.lua"
}
```

Replace the example author and description with your own before distributing it. See the [manifest reference](/docs/manifest) for optional fields.

## Add a menu action

Replace the generated `main.lua` with this example:

```lua
local clicks = 0

mc3.on("init", function()
    mc3.log("Loaded " .. mc3.mod.name())
end)

local registered = mc3.menu.add_button("Hello World", function()
    clicks = clicks + 1
    mc3.ui.dialog("Hello World", "Button pressed " .. tostring(clicks) .. " time(s).")
end)

if not registered then
    mc3.warn("Could not register the Hello World button")
end
```

Register the button once while the script loads. Registering it on every tick would consume the runtime’s [menu-button allowance](/docs/api/menu).

## Validate and package

From the parent directory:

```bash
mcdk validate my-first-mod
mcdk build my-first-mod -o dist/my-first-mod.zip
```

Read warnings as well as errors. If `luac` is unavailable, validation skips its optional Lua syntax check; a valid manifest alone does not prove that a script will run successfully in the game.

## Import on Android

1. Transfer `dist/my-first-mod.zip` to your Android device.
2. Open **MC3DR Mods**. Depending on the installed release, the entry is provided through a launcher icon or the game’s title-screen card.
3. Choose **Import Mod (.zip)** and select the ZIP.
4. Enable the imported mod and choose **Save & Launch**.
5. In the Main Menu, press **Hello World** to open the greeting.

Rebuild and re-import the package after changing your local source. This workflow does not assume a live connection between your editor and the Android runtime.

## Keep going

- Read [lifecycle & sandbox](/docs/lifecycle) before using per-frame hooks.
- Try the [TypeScript version](/docs/typescript).
- Open the repository’s [example mods](/docs/examples).
