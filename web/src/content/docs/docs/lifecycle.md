---
title: Lifecycle & sandbox
description: When callbacks run, how to guard gameplay work, and which facilities the Lua sandbox exposes.
section: sdk
---

## Register hooks

Use `mc3.on(event, callback)` at script load time. The runtime supports these event names:

| Event | Timing |
| --- | --- |
| `init` | Once, after enabled mods finish loading. |
| `main_menu` | When the game enters the Main Menu. |
| `tick` | Per rendered frame during the active update tick. |
| `race_start` | When an event or race session starts. |

```lua
mc3.on("race_start", function()
    mc3.log("A race session started")
end)
```

No unregister function is documented. Register a hook once and keep any enable/disable state inside its callback rather than repeatedly registering it.

## Script load is not gameplay

Loading a mod does not mean the player’s vehicle or the city is available. `init` is useful for setup and diagnostics, not for assuming live driving objects exist.

Guard tick-based world work:

```lua
mc3.on("tick", function()
    if not mc3.world.in_gameplay() then
        return
    end

    local player = mc3.car.get_player_pos()
    if not player then
        return
    end

    -- Perform a bounded amount of gameplay work.
end)
```

`in_gameplay()` excludes pause, City Map, save screens, and FMVs. Still check individual API return values: a gameplay guard is not a guarantee that every requested object exists.

## Keep callbacks bounded

The runtime applies an instruction-count budget to script hooks. Avoid unbounded loops, heavy repeated asset loads, and per-frame logging. Load a resource once where possible and store the returned handle.

Errors and budgets are reasons to inspect diagnostics, not to rely on a faulty callback continuing to run. Use [SDK debugging](/docs/debugging) to narrow a failure down.

## Sandbox facilities

Available libraries include `math`, `string`, `table`, and `utf8`. Common language helpers include `pcall`, `xpcall`, `pairs`, `ipairs`, `tonumber`, and `tostring`.

The environment removes `os`, `io`, `package`, and `debug`. Its `require()` is scoped to the current mod. File APIs and mesh loading accept mod-relative paths and reject path traversal and drive roots.

For persistence, use [`mc3.mod.save_data()`](/docs/api/mod#mc3modsave_data) and [`mc3.mod.load_data()`](/docs/api/mod#mc3modload_data).

## Online behavior

Do not assume a local gameplay change is synchronized to other players. Follow the game’s [fair-play room rules](/guide/cheats#public-room-rules), and make gameplay changes in an appropriate room with the other players’ agreement.
