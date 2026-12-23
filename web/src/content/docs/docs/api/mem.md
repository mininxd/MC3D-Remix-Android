---
title: Guest memory
description: Advanced, bounds-checked reads and writes in the recompiled Xbox guest address space.
section: sdk
---

Prefer the higher-level vehicle, world, UI, and persistence APIs whenever they cover the task. Guest-memory access is tied to the game’s address layout and is not a stable substitute for a supported API.

## Address and failure behavior

`va` is an integer **Xbox guest virtual address**, not a native Android pointer. The runtime checks committed address bounds and returns failure for unmapped memory.

Bounds checks do not establish that an address contains the value or structure your mod expects. Use addresses verified for the exact game/release you target. This reference intentionally does not supply guessed addresses.

## Read functions

### mc3.mem.read_u8

`mc3.mem.read_u8(va)` returns **`integer | nil`**, the unsigned 8-bit value at a committed guest address, or `nil` when unavailable.

### mc3.mem.read_u32

`mc3.mem.read_u32(va)` returns **`integer | nil`**, the unsigned 32-bit value at a committed guest address, or `nil` when unavailable.

### mc3.mem.read_f32

`mc3.mem.read_f32(va)` returns **`number | nil`**, the 32-bit floating-point value at a committed guest address, or `nil` when unavailable.

## Write functions

### mc3.mem.write_u8

`mc3.mem.write_u8(va, value)` takes an integer guest address and a byte value in **`0..255`**. Returns a **boolean** indicating success.

### mc3.mem.write_u32

`mc3.mem.write_u32(va, value)` takes an integer guest address and a 32-bit unsigned integer value. Returns a **boolean** indicating success.

### mc3.mem.write_f32

`mc3.mem.write_f32(va, value)` takes an integer guest address and a finite numeric value for a 32-bit float. Non-finite values and invalid pages are rejected. Returns a **boolean** indicating success.

## Authoring guidance

- Check read results against `nil`; a returned zero is still a valid value.
- Check write results instead of assuming a patch applied.
- Avoid memory writes while the expected game state is absent.
- Back up data before testing a mod that changes gameplay state.
- Document the exact release assumptions and follow the [online fair-play rules](/guide/cheats#public-room-rules).

For an unavailable player value, a supported function such as [`mc3.car.get_player_pos()`](/docs/api/car#mc3carget_player_pos) is a better starting point than probing arbitrary guest memory.
