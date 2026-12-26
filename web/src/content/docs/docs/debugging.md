---
title: Debugging
description: Diagnose packaging errors, missing menu buttons, unavailable gameplay objects, and asset-loading failures.
section: sdk
---

## Start with the package

Run the CLI against the folder you actually intend to distribute:

```bash
mcdk validate my-mod
mcdk build my-mod -o dist/my-mod.zip
```

Read every warning. The Lua syntax check is optional when `luac` is absent, OBJ conversion can warn without stopping the packager, and a manifest-only mod can validate while having no useful behavior.

Check that the ZIP contains the correct `metadata.json`, generated `main.lua`, and relative asset paths. Import the newly built ZIP and enable the mod in **MC3DR Mods**.

## Log a useful diagnostic

```lua
mc3.on("init", function()
    mc3.log("Mod", mc3.mod.name(), mc3.mod.version())
    mc3.log("SDK", mc3.version)
end)
```

`mc3.log`, `mc3.warn`, and `mc3.error` tag output with the mod folder and append to `mc3dr/mods/<mod-folder>.log`. The global `print()` also routes to logging. The file records load status and Lua script or event errors too.

Use Android logcat or the game’s **Display Logs** diagnostics. Set Display Logs to **Debug** when gathering detail, then disable unnecessary verbose output afterward. Avoid logging every tick.

## TypeScript compilation fails

Run `npm install` inside the scaffolded TypeScript mod. The packager requires a local or global TypeScriptToLua compiler, or an already-installed compiler available to `npx --no-install`.

Keep Lua target `5.4` and `noImplicitSelf` enabled. Do not use DOM or Node APIs that do not exist in the game’s Lua environment. See [TypeScript](/docs/typescript).

## A menu button is missing

Check the boolean returned by `mc3.menu.add_button()`. The limit is **four buttons per mod** and **sixteen total** across enabled mods. Register buttons once, not inside `tick` or a repeatedly fired menu callback.

Disable other mods while narrowing down a registration or load failure. The exact menu position can differ between releases; look for the label, not an assumed slot after a particular built-in item.

## Vehicle or world functions return nil

`nil` is a documented result when an object or state is unavailable. Guard with `mc3.world.in_gameplay()` and then check the individual function result.

For a road probe, call `snap_ground()` inside a gameplay tick and choose a vertical range that covers the intended road. Do not turn a failed probe into an arbitrary position unless that fallback is intentional.

## A mesh does not appear

Check these separately:

1. Does the asset exist inside the packaged mod at the exact relative path?
2. Did conversion produce a mesh, rather than only a warning?
3. Did `load_mesh()` return a handle?
4. Did `spawn_mesh()` return an instance handle?
5. Does the city filter match the loaded city, or use `-1` intentionally?
6. Are the position, scale, and visibility appropriate?

The CLI checks mesh headers, not complete rendering correctness. See [meshes & 3D objects](/docs/assets/meshes).

## An override does not apply

Mirror the disc path beneath `override/`, check the filename and load order, and confirm that another enabled mod does not replace the same file later. Save partitions and core binaries are outside the override system.

## Report a modding issue

Share the installed APK release, `mc3.version`, the smallest script that reproduces the issue, relevant logs, and the packaging command. Include your compiler versions for TypeScript problems.

Use the [project issue tracker](https://github.com/mininxd/MC3D-Remix-Android/issues) and do not upload copyrighted game assets.
