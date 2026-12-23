---
title: Runtime API reference
description: The mc3 globals and namespaces available to Lua and TypeScript mods.
section: sdk
---

The runtime exposes the `mc3` table to each enabled mod. Lua and TypeScript use the same API; TypeScript’s definitions map Lua `nil` to `undefined` and describe multiple returns using `LuaMultiReturn`.

## Namespaces

| Reference | Use it for |
| --- | --- |
| [Core & events](/docs/api/core) | Runtime version, logging, lifecycle hooks, and mod-local modules. |
| [Mod & save data](/docs/api/mod) | Manifest values, relative files, and persistent string data. |
| [Main menu](/docs/api/menu) | Registering native Main Menu buttons. |
| [Native UI](/docs/api/ui) | Android dialogs/toasts, gameplay banners, and collectible splashes. |
| [Vehicles](/docs/api/car) | Player position, NOS, specials, and gameplay multipliers. |
| [World & meshes](/docs/api/world) | City state, mesh loading/spawning, road probes, and pickup effects. |
| [Guest memory](/docs/api/mem) | Bounds-checked Xbox virtual-memory reads and writes. |

## Reading the signatures

- `?` after a parameter means it is optional.
- `number | nil` means a Lua function can return a number or no value.
- `Vec3` is a table with numeric `x`, `y`, and `z` fields.
- A comma between return values indicates separate Lua return values, not a table.
- Mesh IDs and instance IDs are distinct handles, even though both are integers.
- Functions with no documented return value should not be treated as returning a success flag.

Examples use Lua unless a code block says TypeScript. Argument names may use snake_case in the Lua annotations and camelCase in the TypeScript definitions; calls are positional.

## Runtime availability

Check `mc3.world.in_gameplay()` before tick-based gameplay work, then check each returned optional value. A player vehicle, city, or render object can be unavailable even though the mod itself loaded correctly.

The definitions describe the repository’s SDK, not a compatibility guarantee for every released APK. Keep `mc3.d.ts` or `mc3_types.lua` aligned with the release you target.

## Definition sources

- [TypeScript definitions](https://github.com/mininxd/MC3D-Remix-Android/blob/main/modsdk/mc3.d.ts)
- [LuaLS definitions](https://github.com/mininxd/MC3D-Remix-Android/blob/main/modsdk/mc3_types.lua)
- [SDK README](https://github.com/mininxd/MC3D-Remix-Android/blob/main/modsdk/README.md)
