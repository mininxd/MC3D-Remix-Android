---
title: Main menu
description: Register a labelled native Main Menu button with a Lua callback.
section: sdk
---

## mc3.menu.add_button

```lua
local registered = mc3.menu.add_button(label, callback)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `label` | String | Text displayed on the menu button. |
| `callback` | Function with no arguments | Runs when the player presses the button. |

Returns a **boolean** indicating whether the button registered.

The runtime limits registration to **four buttons per mod** and **sixteen buttons total** across enabled mods. Register once when the entry script loads, not on every tick or each menu entry.

```lua
local registered = mc3.menu.add_button("About this mod", function()
    mc3.ui.dialog(mc3.mod.name(), "Version " .. mc3.mod.version())
end)

if not registered then
    mc3.warn("Menu button registration failed")
end
```

## Menu position

The repository’s Lua annotations describe insertion after Options, while the TypeScript comment describes insertion after Modloader. Treat the label and successful registration as the stable interface rather than relying on an exact built-in menu position.

## Choosing a callback

A Main Menu callback is suitable for a dialog, configuration action, or diagnostic. It does not imply that the player is currently driving. Check the return values of any vehicle or world API called from it.

See [native UI](/docs/api/ui) for the supported dialog, toast, and gameplay-HUD functions.
