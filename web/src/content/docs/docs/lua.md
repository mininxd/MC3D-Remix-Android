---
title: Lua
description: Use Lua 5.4 directly, organize mod-local modules, and handle unavailable runtime values.
section: sdk
---

## Entry script

The runtime loads the Lua file named by `entry` in `metadata.json`, defaulting to `main.lua`. Top-level code runs while the mod loads; register lifecycle callbacks there.

```lua
mc3.log("Loading " .. mc3.mod.name())

mc3.on("init", function()
    mc3.log("Enabled mods have loaded")
end)
```

The entry script is limited to **512 KiB**. Keep large asset data in separate files instead of embedding it in the script.

## Guard gameplay access

Vehicle and world APIs may return `nil` outside driving. A tick callback should check the active gameplay state before using them:

```lua
mc3.on("tick", function()
    if not mc3.world.in_gameplay() then
        return
    end

    local position = mc3.car.get_player_pos()
    if not position then
        return
    end

    -- Use position.x, position.y, and position.z here.
end)
```

Avoid logging on every frame in a normal gameplay loop. Log state changes or a specific failure instead.

## Mod-local modules

The sandbox provides a mod-scoped `require()`. Keep helper Lua files inside the same mod folder:

```text
my-mod/
  metadata.json
  main.lua
  messages.lua
```

An example `messages.lua`:

```lua
return {
    greeting = "Hello from a local module!"
}
```

Load it from `main.lua`:

```lua
local messages = require("messages")
mc3.ui.toast(messages.greeting)
```

This loader does not give mods access to arbitrary operating-system packages. See [core APIs](/docs/api/core#require).

## Multiple return values

Some APIs use Lua’s multiple returns. Keep both values when they matter:

```lua
local content, err = mc3.mod.read_file("settings.txt")
if content then
    mc3.log(content)
else
    mc3.warn(err or "Could not read settings.txt")
end

local current, capacity = mc3.car.get_nos()
if current ~= nil and capacity ~= nil then
    mc3.log("NOS bottles", current, capacity)
end
```

## Available standard libraries

The sandbox includes `math`, `string`, `table`, `utf8`, and common functions such as `pcall`, `pairs`, `ipairs`, `tonumber`, and `tostring`. It removes operating-system and debugging libraries including `os`, `io`, `package`, and `debug`.

Use [`mc3.mod`](/docs/api/mod) for supported mod-local file and save operations, rather than Lua’s `io` library.
