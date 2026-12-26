---
title: World & meshes
description: City state, native mesh resources and instances, ground probes, flares, and collectible pickup effects.
section: sdk
---

## City and gameplay state

### mc3.world.city_id

`mc3.world.city_id()` returns **`integer | nil`**, the active city ID or `nil` when unavailable.

| ID | City |
| --- | --- |
| `0` | San Diego |
| `1` | Atlanta |
| `2` | Detroit |
| `3` | Tokyo |

The mesh-spawn city filter also accepts `-1` for all cities; `-1` is not an additional city returned by this list.

### mc3.world.city_name

`mc3.world.city_name()` returns a **string** containing the active city name, or an empty string when no name is available.

### mc3.world.in_gameplay

`mc3.world.in_gameplay()` returns a **boolean**. It is true during active driving and excludes pause, City Map, save screens, and FMVs. Use it before tick-based world operations.

## Load a resource

### mc3.world.load_mesh

```lua
local mesh_id = mc3.world.load_mesh(relative_path)
```

`relative_path` is a string inside the mod folder. Returns **`integer | nil`**, a loaded mesh handle or `nil` when loading fails.

Accepts native ASCII `1.10` and documented binary `2.00` / `2.1x` meshes. An `.obj` path can trigger conversion of its OBJ/MTL data into a native mesh. Absolute and traversal paths are rejected.

When shipping only converted meshes, pass the `.mesh` path directly. SDK preview `0.1.6` also checks for a sibling `.mesh` when an `.obj` file is absent. Native model construction happens on the render thread. Check `mods/<folder>.log` for the result after entering gameplay.

### mc3.world.load_obj

`mc3.world.load_obj(relative_path)` is a compatibility alias for `load_mesh()`, with the same **`integer | nil`** result and native-mesh conversion behavior.

## Spawn an instance

### mc3.world.spawn_mesh

```lua
local instance_id = mc3.world.spawn_mesh(
    mesh_id, x, y, z, scale, spin_speed, bob_amplitude, city_id
)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `mesh_id` | Integer | A handle returned by `load_mesh()` or `load_obj()`. |
| `x`, `y`, `z` | Numbers | World position. |
| `scale` | Optional number | Uniform scale. |
| `spin_speed` | Optional number | Y-axis rotation speed, radians per second. |
| `bob_amplitude` | Optional number | Vertical sine-wave amplitude, meters. |
| `city_id` | Optional integer | City visibility filter; `-1` for all cities. |

Returns **`integer | nil`**, an instance handle or `nil` on failure. Instance handles are not mesh resource handles. Supply explicit optional values when your mod depends on a particular behavior rather than assuming undocumented defaults.

See [meshes & 3D objects](/docs/assets/meshes#spawn-a-mesh-during-gameplay) for a complete example.

### mc3.world.spawn_mesh_scaled

```lua
local id = mc3.world.spawn_mesh_scaled(mesh_id, x, y, z, 1.2, 1, 0.8, 0, 0, -1)
```

SDK preview `0.1.6` takes three required scale factors in local X, Y, Z order after the position. The remaining arguments match `spawn_mesh`: spin speed, bob amplitude and city ID. The example turns off spin and bob. The axes stay aligned with the mesh as it spins. Each finite factor is clamped to `0.01..100`. Returns an instance ID or `nil` for an unknown mesh or non-finite scale.

## Update and remove instances

### mc3.world.set_mesh_scale

`mc3.world.set_mesh_scale(instance_id, sx, sy, sz)` changes all three scale factors on one instance. It uses the same limits as `spawn_mesh_scaled` and returns `false` if the instance is missing or a scale is non-finite. Call it with `(instance_id, 1, 1, 1)` to restore the mesh's original size.

### mc3.world.set_mesh_pos

`mc3.world.set_mesh_pos(instance_id, x, y, z)` takes an integer instance ID and numeric coordinates. Returns a **boolean** indicating whether the instance was updated.

### mc3.world.set_mesh_visible

`mc3.world.set_mesh_visible(instance_id, visible)` takes an integer instance ID and a boolean. Returns a **boolean** indicating whether the visibility change was applied.

### mc3.world.remove_mesh

`mc3.world.remove_mesh(instance_id)` takes an integer instance ID and returns a **boolean** indicating whether the instance was removed.

### mc3.world.clear_meshes

`mc3.world.clear_meshes()` takes no arguments. Clears spawned instances and schedules native model cleanup. No return value is documented.

## Road and race queries

### mc3.world.snap_ground

```lua
local ground_y = mc3.world.snap_ground(x, z, top_y, bottom_y)
```

| Parameter | Type | Default / meaning |
| --- | --- | --- |
| `x`, `z` | Numbers | Horizontal world position. |
| `top_y` | Optional number | Top of the probe range; default `50.0`. |
| `bottom_y` | Optional number | Bottom of the range; default `-20.0`. |

Returns **`number | nil`**, the static road/terrain height or `nil` if no usable result is available. Call inside `tick` during gameplay. Choose a probe interval that covers the intended road; a failed probe is not a valid height.

### mc3.world.get_flare_positions

`mc3.world.get_flare_positions()` takes no arguments and returns **`Vec3[]`**, positions for active race flares in the currently loaded city. A `Vec3` contains numeric `x`, `y`, and `z` fields.

## Pickup effects

### mc3.world.spawn_pickup_fx

```lua
local spawned = mc3.world.spawn_pickup_fx(x, y, z, ground_y)
```

Takes numeric world coordinates and an optional numeric `ground_y`. Returns a **boolean** indicating whether the native collectible pickup burst spawned. The Lua definitions describe the native effect as a 500-particle burst.

Use it when an item is collected, rather than continuously every frame. Combine it with [`mc3.ui.collectible_splash()`](/docs/api/ui#mc3uicollectible_splash) for the native collectible notification.
