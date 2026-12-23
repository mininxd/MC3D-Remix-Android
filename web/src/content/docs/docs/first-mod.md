---
title: Your first mod
description: Scaffold a Lua mod, add a Main Menu button, and package a ZIP for the Android mod manager.
section: sdk
---

This walkthrough creates a small menu greeting. It does not change game data or require the player to be driving.

## Scaffold the project

After [installing the CLI](/docs/installation), run:

```bash
mcdk init
```

Follow the interactive prompts. For this walkthrough, choose **Hello World** as the name, **Lua** as the language, and **hello-world** as the project folder. Enter your own author name and description.

```text
hello-world/
  metadata.json
  main.lua
  override/
```

## Check the manifest

Open `hello-world/metadata.json`. The scaffold writes the values you entered and points the runtime at `main.lua`. For example:

```json
{
  "mod_name": "Hello World",
  "description": "Adds a greeting button to the Main Menu.",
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
mcdk validate hello-world
mcdk build hello-world -o dist/hello-world.zip
```

Read warnings as well as errors. If `luac` is unavailable, validation skips its optional Lua syntax check; a valid manifest alone does not prove that a script will run successfully in the game.

## Import on Android

1. Transfer `dist/hello-world.zip` to your Android device.
2. Open **MC3DR Mods**. Depending on the installed release, the entry is provided through a launcher icon or the game’s title-screen card.
3. Choose **Import Mod (.zip)** and select the ZIP.
4. Enable the imported mod and choose **Save & Launch**.
5. In the Main Menu, press **Hello World** to open the greeting.

Rebuild and re-import the package after changing your local source. This workflow does not assume a live connection between your editor and the Android runtime.

## Keep going

- Read [lifecycle & sandbox](/docs/lifecycle) before using per-frame hooks.
- Try the [TypeScript version](/docs/typescript).
- Open the repository’s [example mods](/docs/examples).
