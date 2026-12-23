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

## Nitrous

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
