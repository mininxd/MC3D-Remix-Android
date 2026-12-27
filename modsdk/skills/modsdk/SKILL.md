---
name: modsdk
description: Create, edit, validate, and package Lua or TypeScript mods for MC3D Remix Android with MCDK. Use when working on metadata.json, mc3 APIs, vehicle or motorcycle attachments, OBJ or mesh assets, overrides, or MCDK builds.
---

# MCDK mod development

Use this skill when creating or changing a mod for MC3D Remix Android.

## Establish the project

1. Read the installed SDK's `llm.txt` and the relevant sections of `README.md`.
2. Inspect the target mod's `metadata.json`, entry script, assets, and current git changes before editing.
3. Preserve its language, folder names, stable IDs, assets, and behavior unless the user asked to change them.
4. For a new project, use `mcdk init`. Keep the project outside the SDK install directory.
5. Check `mc3.d.ts` or `mc3_types.lua` before using an API. Do not make up runtime functions.

## Metadata and packaging

- Keep non-empty `mod_name`, `description`, `author`, and `version` fields.
- `mcdk init` generates `mod_id` from the project folder name. With `--in-place`, it uses the display name. IDs are lowercase ASCII letters, digits, dots, underscores, or hyphens, up to 64 characters.
- Keep `mod_id` stable and check for collisions when coordinating with other mods. The current Android loader treats it as informational and still matches installations by folder name.
- Existing mods without `mod_id` can still validate; the validator reports a warning.
- TypeScript is compiled to Lua 5.4 before packaging. Run `npm install` in a TypeScript project before building.
- Run `mcdk validate <mod-dir>` and `mcdk build <mod-dir>`. Review the ZIP contents and test the mod in the Android app.

## Vehicles and motorcycle riders

- `mc3.car.register_vehicle` uses a supported vehicle class as a donor for physics and collision. Custom meshes change the rendered geometry.
- Custom geometry is used in the garage and offline driving. Online play and replays use the stock model.
- For a motorcycle, use `Chopper` or `SportBike` when appropriate. Include custom rider geometry in the mod and attach it with the vehicle's `rider` field.
- OBJ attachments use an object or group name, for example `rider = {groups = "rider", x = 0, y = 0, z = 0}`. Confirm the name exists in the OBJ. Mesh-handle attachments use `{mesh = handle, x = ..., y = ..., z = ...}` with a mesh-backed vehicle.
- Add `rider.animation = {lean = 0.28, turn = 0.12, tuck = 0.10, brake = 0.15}` for procedural rigid-mesh motion driven by steering, speed, and brake input. Angles are radians; tuck is meters. It does not skin or animate individual bones.
- Attachment positions are vehicle-local meters. Follow the axis and units settings used by the vehicle.
- Native named rider selection has no supported SDK setter or stable name-to-index mapping. Do not infer indices from asset-page numbers, model names, or `RiderIdx`.

## Runtime boundaries

- Mods run in an isolated Lua 5.4 environment. The sandbox removes `os`, `io`, `package`, and `debug`; FFI is unavailable.
- Use `mc3.mod.read_file`, `save_data`, and `load_data` for mod-scoped files and persistence.
- Keep file paths relative to the mod and avoid `..`, drive-root, or absolute paths.
- Use the lifecycle hooks and APIs documented in `README.md`. Guard gameplay-only work with `mc3.world.in_gameplay()` when needed.
- Do not edit generated native code or rely on undocumented guest-memory addresses. Use documented `mc3.mem` functions only when the mod request requires them.

## Finish

Report the commands actually run and their outcomes. If Android installation or gameplay testing was not possible, say so explicitly. Do not claim a mod works in-game based only on validation or ZIP creation.
