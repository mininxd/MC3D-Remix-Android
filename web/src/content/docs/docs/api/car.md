---
title: Vehicles
description: Player position, special ability fill, nitrous, motorcycle bonuses, and gameplay multipliers.
section: sdk
---

Vehicle state may be unavailable outside driving. Check optional return values and keep gameplay changes out of standard online rooms when they would affect fair play.

## mc3.car.get_player_pos

```lua
local position = mc3.car.get_player_pos()
```

Takes no arguments. Returns **`Vec3 | nil`**, where `Vec3` has numeric `x`, `y`, and `z` world coordinates in meters. Returns `nil` when no player driving position is available.

## Player car size (SDK preview 0.1.6)

`mc3.car.set_scale(x, y, z)` sets the width, height and length multipliers for the local player's car and wheels during offline driving. The axes turn with the car. Collision bounds, handling and saves stay unchanged. The visual change is inactive in the garage, during replays and in online sessions.

```lua
if mc3.car.set_scale then
    mc3.car.set_scale(1.15, 1, 1) -- 15% wider
    local size = mc3.car.get_scale()
    mc3.log("Car scale", size.x, size.y, size.z)
end
```

The setter clamps each finite number to `0.01..100` and returns `true` on success. NaN or infinity returns `false` and preserves the previous setting. `mc3.car.get_scale()` returns a fresh `{x, y, z}` table. All mods share the last accepted setting. `mc3.car.reset_scale()` restores `(1, 1, 1)` and returns no values. Reloading mods also resets the scale before scripts run again.

## Special ability fill

### mc3.car.get_special_fill

`mc3.car.get_special_fill()` returns **`number | nil`**, the current Zone / Agro / Roar meter ratio in `0.0..1.0`.

### mc3.car.set_special_fill

`mc3.car.set_special_fill(value)` accepts a number, clamps it to `0.0..1.0`, and returns a **boolean** indicating whether it was written.

```lua
if mc3.world.in_gameplay() then
    local fill = mc3.car.get_special_fill()
    if fill ~= nil then
        mc3.log("Special fill", fill)
    end
end
```

## Airborne controls (SDK 1.1)

Call these functions from a `tick` handler. `mc3.car.weight_transfer_held()` reads the latest mapped input after touch, keyboard, controller and overlay processing. Automatic Weight Transfer on bikes counts as a press.

`mc3.car.get_air_state()` returns `nil` outside active offline driving, during replays and race staging, or when physics data is unavailable. Otherwise it returns:

- `vehicle_id`: an identifier for this vehicle instance. Clear pending rewards when it changes or the state becomes unavailable.
- `airborne`: `true` when no wheel has contact. A wheelie still counts as grounded.
- `dt`: elapsed simulation time in seconds.
- `up_y`: the vertical component of the vehicle’s up vector, from −1 (inverted) to 1 (upright).

`mc3.car.spin_airborne(degrees_per_second)` turns the vehicle around the world’s vertical axis for one airborne tick. The rate is clamped to ±1440°/s. It returns `true` on success. Stop calling it to stop adding rotation.

```lua
mc3.on("tick", function()
    local state = mc3.car.get_air_state()
    if state and state.airborne and mc3.car.weight_transfer_held() then
        mc3.car.spin_airborne(720)
    end
end)
```

### Native rotation and boost rewards (SDK 1.2)

Call `mc3.car.scale_air_rotation(1.75)` each airborne tick to speed up the existing rotation by 75% while Weight Transfer is held. A centered stick adds no commanded turn. The multiplier applies to the full physics rotation, including any existing tumble. It resets each tick and is clamped to `1..3`. The function returns `true` when tracking starts.

On the following tick, `get_air_state()` includes `rotation_x`, `rotation_y` and `rotation_z`: signed world-axis increments in radians summed over tracked physics steps, or zero without tracking. Include the sample on touchdown. Use `2 * math.pi` radians per revolution.

`mc3.car.try_reward_boost()` attempts one free native nitro burst. It returns `true` only when a burst starts. For consecutive boosts, wait while `get_air_state().nitro_active` is true and retry on a later tick. The player keeps their bottles, capacity and upgrades. Both calls require active offline driving.

### Analog spins and flips (SDK 1.3)

Call `mc3.car.control_air_rotation(scale, minimum_dps)` once per offline driving tick. Hold Weight Transfer while airborne and steer left or right for a flat spin around world up. Push the stick up or down for a flip around the vehicle’s right axis. The function returns `"spin"`, `"flip"`, or `nil` when inactive. Repeated calls in the same tick reuse the first active command.

```lua
mc3.on("tick", function()
    local state = mc3.car.get_air_state()
    if state and state.airborne then
        mc3.car.control_air_rotation(1.75, 360)
    end
end)
```

The stronger axis wins outside a 0.15 dead zone. Near a diagonal the previous choice stays active until the difference reaches 0.08. The target is the larger of the native speed in that direction and the minimum times stick deflection, multiplied by `scale` (1 to 3). `minimum_dps` defaults to 360°/s and accepts 0 to 720. At 1.75× that gives a full-stick minimum target of 630°/s and a half-stick minimum of 315°/s. The target is capped at 1440°/s and 150° per tick. Releasing the controls leaves the game’s momentum in effect. An active command takes precedence over `scale_air_rotation` for that tick.

`get_air_state()` also reports:

- `steer`: mapped steering, from left (−1) to right (+1), including touch arrows.
- `lean`: vertical stick input, from down (−1) to up (+1).
- `air_time`: the game’s airborne timer in seconds, zero on contact.
- `spin_delta` and `flip_delta`: signed changes in heading and local pitch in radians. Read every tick, including the landing tick. The first sample after a gap or vehicle change is zero. Heading is skipped when the right axis is nearly vertical.

### Barrel rolls and combined tricks (SDK 1.4)

Call `mc3.car.control_air_tricks(scale, minimum_dps)` once per airborne tick. Hold Weight Transfer and steer left or right to roll around the vehicle's forward axis. Push up or down to flip around its right axis. Each axis activates at 0.15 deflection, so diagonal input can do both at once. The function returns `"roll"`, `"flip"`, `"roll+flip"`, or `nil` when inactive.

This example logs the net angles in radians on touchdown. It keeps measuring the last active axes while the vehicle coasts.

```lua
local vehicle, mode
local roll, flip = 0, 0
mc3.on("tick", function()
    local state = mc3.car.get_air_state()
    if not state or state.vehicle_id ~= vehicle then
        vehicle, mode = state and state.vehicle_id, nil
        roll, flip = 0, 0
    end
    if not state then return end

    if mode == "roll" or mode == "roll+flip" then roll = roll + state.roll_delta end
    if mode == "flip" or mode == "roll+flip" then flip = flip + state.flip_delta end
    if state.airborne then
        mode = mc3.car.control_air_tricks(1.35, 360) or mode
    elseif mode then
        mc3.log("Landing: roll", roll, "flip", flip, "up_y", state.up_y)
        mode, roll, flip = nil, 0, 0
    end
end)
```

The rate and limits from `control_air_rotation` apply to each axis separately. With `scale = 1.35` and the default `minimum_dps = 360`, the minimum target is 486°/s at full deflection and 243°/s at half deflection. During a roll, the command replaces the vehicle's usual Weight Transfer steering yaw.

Use one control function per tick. Once `control_air_tricks` or `control_air_rotation` starts a turn, repeating that call returns the same mode. The other function returns `nil`, and `scale_air_rotation` adds no extra multiplier.

`get_air_state()` reports `roll_delta` and `flip_delta` in radians for the **previous** tick. Right rolls and downward stick input give positive deltas. Read both before issuing the next command, including on touchdown. Add each signed delta to its own running total. Each time a total reaches `2 * math.pi` in either direction, count one turn and keep the signed remainder. Check `up_y` on landing before rewarding the jump. For example, `mc3.ui.collectible_splash("+1 BARREL ROLL  +1 FLIP")` shows the native pickup message for one of each.

SDK 1.4 also adds these fields to `get_air_state()`:

- `hydraulics_installed` and `hydraulics_active`: whether the vehicle has hydraulics and whether the driver has engaged them.
- `has_nos`: whether the vehicle has nitrous capacity. Use `nitro_active` to check for a burst in progress.
- `is_bike`: `true` for a motorcycle.
- `speed_kmh`: the vehicle's speed in km/h.

### Opponent rolls and flips (SDK 1.5)

Call `mc3.car.control_ai_tricks()` each tick to enable stunts during an offline race. It returns no value. Multiple calls in the same tick have the same effect as one call.

```lua
if mc3.car.control_ai_tricks then
    mc3.on("tick", mc3.car.control_ai_tricks)
end
```

Four-wheeled opponents with standard race drivers alternate between rolls and flips. Cruise challengers, traffic and special event drivers are excluded. A jump qualifies after 0.15 seconds on the ground if the car takes off mostly upright (`up_y >= 0.8`) with at least 5 m/s of upward speed. Each attempt stops on wheel contact or after one turn. Player controls, stunt messages and nitro rewards remain separate.

## Nitrous

### mc3.car.add_nos

`mc3.car.add_nos(count)` accepts an integer and returns the number of bottles granted. Call it once on landing to award a jump. It increases the current vehicle’s live maximum and capacity only as needed, up to 10 bottles in total, and leaves saved upgrades unchanged. It returns `0` for nonpositive requests, full inventory, missing nitro data, or calls outside active offline driving ticks.

### mc3.car.refill_nos

`mc3.car.refill_nos()` takes no arguments, restores NOS to equipped capacity, and returns a **boolean** indicating whether the refill succeeded.

### mc3.car.is_bike

`mc3.car.is_bike()` takes no arguments and returns a **boolean** indicating whether the player is driving a Chopper or Sport Bike.

### mc3.car.get_nos

`mc3.car.get_nos()` returns **`integer | nil, integer | nil`**: current and maximum nitrous bottle counts. Both can be `nil` when unavailable.

```lua
local current, maximum = mc3.car.get_nos()
if current ~= nil and maximum ~= nil then
    mc3.log("NOS", current, "of", maximum)
end
```

### mc3.car.set_bike_nos_bonus

`mc3.car.set_bike_nos_bonus(bonus)` accepts an integer in **`0..10`** and grants additional nitro capacity to player motorcycles while active, including bikes without an existing upgrade. No return value is documented.

Do not confuse this bonus-capacity setting with `refill_nos()`, which fills the currently available bottles.

## Gameplay multipliers

These setters accept a number and have no documented return value. Treat them as gameplay changes when choosing online rooms.

### mc3.car.set_special_recharge_mult

`mc3.car.set_special_recharge_mult(mult)` scales special-ability recharge speed. The documented clamped range is **`0.1..5.0`**.

### mc3.car.set_ai_ratio_mult

`mc3.car.set_ai_ratio_mult(mult)` scales AI opponent pace. The documented clamped range is **`0.1..4.0`**.

### mc3.car.set_rubberband_mult

`mc3.car.set_rubberband_mult(mult)` scales AI rubberbanding strength. The documented clamped range is **`0.0..3.0`**.

Use the [runtime definitions](https://github.com/mininxd/MC3D-Remix-Android/blob/main/modsdk/mc3_types.lua) matching your target APK. Do not assume a multiplier change is automatically synchronized to other clients.
