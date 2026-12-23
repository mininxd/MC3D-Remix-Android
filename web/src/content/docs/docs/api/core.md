---
title: Core & events
description: Runtime version, tagged diagnostics, lifecycle callbacks, print, and mod-local require.
section: sdk
---

## mc3.version

```lua
mc3.version -- string
```

The SDK runtime version string. The repository’s documented runtime value is `"1.0"`; read the installed value rather than hardcoding it into diagnostics. This is a property, not a function.

```lua
mc3.log("SDK version", mc3.version)
```

## Logging

### mc3.log

```lua
mc3.log(...)
```

Logs an informational message, tagged with the mod’s folder name. Accepts a variable number of arguments and has no documented return value.

### mc3.warn

```lua
mc3.warn(...)
```

Logs a warning with the same mod tag. Use it for a condition you can handle, such as a missing optional data file.

### mc3.error

```lua
mc3.error(...)
```

Writes an error-level diagnostic. It is a logging function; do not confuse it with Lua’s global `error()` behavior.

### print

```lua
print(...)
```

The sandbox redirects `print()` to `mc3.log()`. Prefer the explicit log functions when severity matters.

## mc3.on

```lua
mc3.on(event, callback)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `event` | String | `init`, `main_menu`, `tick`, or `race_start`. |
| `callback` | Function with no arguments | Called when that event fires. |

No return value is documented. Register callbacks once at script load time. The documented API does not expose an unsubscribe function.

```lua
mc3.on("init", function()
    mc3.log("Initialized", mc3.mod.name())
end)

mc3.on("race_start", function()
    mc3.log("Race session started")
end)
```

Read [lifecycle & sandbox](/docs/lifecycle) for event timing and gameplay guards.

## require

```lua
local module = require(module_path)
```

Loads a helper Lua module from inside the current mod folder and returns its exported value. `module_path` is a string. The loader is scoped to the mod; it does not provide access to arbitrary filesystem locations or operating-system libraries.

For example, `require("messages")` loads a mod-local helper such as `messages.lua`. See the [Lua module example](/docs/lua#mod-local-modules).

Handle a potentially failing module load with normal Lua error handling when appropriate:

```lua
local ok, result = pcall(require, "messages")
if not ok then
    mc3.warn("Could not load messages module", result)
end
```
