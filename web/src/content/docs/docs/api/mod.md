---
title: Mod & save data
description: Read manifest identity, access mod-local files, and persist a bounded string in save.dat.
section: sdk
---

## Identity accessors

These functions take no arguments and return strings.

### mc3.mod.name

`mc3.mod.name()` returns the display name from the manifest’s `mod_name` field.

### mc3.mod.folder

`mc3.mod.folder()` returns the mod’s folder name inside `mc3dr/mods/`.

### mc3.mod.dir

`mc3.mod.dir()` returns the resolved absolute Android directory for this mod. Use it for diagnostics; supported file-loading APIs still take relative paths.

### mc3.mod.version

`mc3.mod.version()` returns the manifest’s version string, not the SDK version. Use `mc3.version` for the runtime version.

### mc3.mod.author

`mc3.mod.author()` returns the manifest’s author string.

```lua
mc3.log(mc3.mod.name(), mc3.mod.version(), mc3.mod.author())
mc3.log("Installed in", mc3.mod.dir())
```

## mc3.mod.read_file

```lua
local content, err = mc3.mod.read_file(relative_path)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `relative_path` | String | File path inside this mod folder. |

Returns **`string | nil, string | nil`**: file bytes as a string, or `nil` plus an error message. The documented maximum file size is **512 KiB**. Absolute paths and traversal using `..` are rejected.

```lua
local content, err = mc3.mod.read_file("settings.txt")
if not content then
    mc3.warn(err or "settings.txt is unavailable")
    return
end
mc3.log(content)
```

The TypeScript definition represents both return values as `LuaMultiReturn<[string | undefined, string | undefined]>`.

## mc3.mod.save_data

```lua
local saved = mc3.mod.save_data(data)
```

`data` is a string. Returns a boolean indicating whether saving succeeded. Persists up to **64 KiB** in `save.dat` inside the mod folder, across application restarts.

Serialize your own state to a string before calling this API. No JSON encoder is documented as a runtime global.

```lua
local collected = 3
if not mc3.mod.save_data(tostring(collected)) then
    mc3.warn("Could not save collectible progress")
end
```

## mc3.mod.load_data

```lua
local data = mc3.mod.load_data()
```

Takes no arguments. Returns a saved string, or `nil` if no saved data is available.

```lua
local collected = tonumber(mc3.mod.load_data() or "0") or 0
mc3.log("Saved collectible count", collected)
```

This is mod-local persistence, not a direct editor for the game’s career save. Validate parsed values before using them in gameplay.
