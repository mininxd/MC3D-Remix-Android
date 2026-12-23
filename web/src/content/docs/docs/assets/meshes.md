---
title: Meshes & 3D objects
description: Convert Wavefront assets to native MC3 meshes and place mod-owned objects in the game world.
section: sdk
---

## Native mesh pipeline

World objects render through MC3’s native `mshFile`, `modModel`, and `modShader` pipeline. The loader accepts ASCII `.mesh` version `1.10` and the documented binary `2.00` / `2.1x` formats.

For authored Wavefront assets, the SDK converts `.obj` plus referenced `.mtl` materials into ASCII `1.10` meshes. Keep the OBJ and its material file together inside your mod.

## Convert an OBJ

```bash
mcdk convert-obj model.obj -o model.mesh
```

Use `--scale` for uniform coordinate scaling and `--center` to center vertices around the bounding-box origin.

The converter maps material properties `Ka`, `Kd`, `Ks`, and `Ns` into native ambient, diffuse, specular, and power values. It splits material packets so different materials can use their own native shader buckets.

## Conversion during build and load

`mcdk build` automatically converts missing or older `.mesh` files beside `.obj` files, unless `--no-convert-obj` is set. Reconvert explicitly after changing only a material file, because the build’s stale-file check compares the OBJ timestamp.

The Android loader can also accept an `.obj` path through `mc3.world.load_mesh()`, convert it, and cache the native mesh. Pre-converting makes the packaged result easier to inspect and avoids depending on first-load conversion.

## Spawn a mesh during gameplay

This example follows the SDK’s native-object starter pattern. Supply your own `model.mesh`; the coordinates are illustrative and must be chosen for your asset and city.

```lua
local mesh_id = mc3.world.load_mesh("model.mesh")
local instance_id = nil
local CITY_TOKYO = 3

mc3.on("tick", function()
    if not mesh_id or not mc3.world.in_gameplay() then
        return
    end
    if mc3.world.city_id() ~= CITY_TOKYO or instance_id then
        return
    end

    local ground_y = mc3.world.snap_ground(-185.0, 120.0, 24.0, -20.0)
    if not ground_y then
        return
    end

    instance_id = mc3.world.spawn_mesh(
        mesh_id, -185.0, ground_y + 1.15, 120.0,
        1.15, 2.0, 0.14, CITY_TOKYO
    )
end)
```

`load_mesh()` returns a mesh handle. `spawn_mesh()` returns a different handle for the placed instance. Do not interchange them.

## Position, visibility, and cleanup

Use `set_mesh_pos()` and `set_mesh_visible()` on a spawned instance. `remove_mesh()` removes one instance; `clear_meshes()` clears spawned instances and schedules model cleanup.

The spawn options include scale, spin speed in radians per second around Y, bob amplitude in meters, and a city filter. City `-1` means all cities.

See the complete [world API](/docs/api/world) and the [extra-collectibles example](/docs/examples#extra-collectibles).
