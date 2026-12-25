# Air control regression checks

From the repository root, with the recompilation SDK in `../XboxXBE-Recomp`:

```sh
c++ -std=c++20 -Isrc -Inative/compat -I../XboxXBE-Recomp/runtime modsdk/tests/air_control.cpp -o /tmp/air_control
/tmp/air_control
```

`air_control.cpp` checks integrator timing, analog rates, signed roll and pitch on a rotated vehicle, and coasting. It needs no game image. In a diagonal turn, measuring each angle with its own `atan2` counts too much. A 90° rotation about an axis halfway between right and back should give about 63.64° on each axis, with opposite signs. The SDK projects each tick's world rotation onto the starting axes. When tracking stops it recovers the relative rotation from consecutive poses.

## Driving checks

Use a car and a bike offline. Start each jump upright, hold Weight Transfer and call `control_air_tricks(1.35, 360)` on each airborne tick. Read the deltas on the next tick, including touchdown.

- With zero initial angular velocity, a full right input targets +486°/s of roll. Left reverses the sign. Up targets −486°/s of pitch and down targets +486°/s. Half input halves these minimum targets.
- At full deflection on both axes, expect `"roll+flip"` and both signed rates. A physical stick with a circular range can deliver less than full deflection on each axis at a diagonal. Compare with the reported `steer` and `lean`.
- Verify that an active roll suppresses Weight Transfer yaw only for the player. MC3 calls `0x3423D0` with return addresses `0x126FF2` (car) and `0x12E61A` (bike). Other callers and the SDK 1.3 spin command retain native yaw.
- Release Weight Transfer, center the stick, touch down or open a menu. Each should stop new commands. Continuing angular momentum can still move the vehicle.
- For the Rumble mod, check a full turn, a partial turn reversed before completion, a combined jump, and an inverted landing. An upright landing with a full turn on each axis should show just one phrase from `stuntlist.json` with no counts or stunt labels and start two successive free nitro bursts. Check that the bottle count stays the same.

- After counting full turns, 315° of roll and 45° of flip earn one more roll. Try reversing the axes and signs. Neither 315° + 44° nor 180° + 180° earns a burst. Consecutive successes should use different phrases from `stuntlist.json`.

## Offline opponents (SDK 1.5)

- Call `control_ai_tricks()` every tick in a standard offline race. Take two four-wheeled opponents over a ramp with at least 5 m/s of upward speed. Each upright car should start one turn, alternate axes on the next qualifying jump and stop at touchdown. Repeat with two listeners; the rate should stay at 720°/s.
- Check a short bounce, pause, countdown, cruise, replay and online play. No new AI rotation should apply. Check that traffic and motorcycles stay unaffected, and an AI-only jump gives the player no message or nitro.

## Rumble Racing reference

Static reference: PS2 `SLUS_201.74`, SHA-256 `e3c2c19b5fdeeac9fb1f5a9b893346e7892e564796fa2f74fc40ae17a8ade594`. The addresses below are virtual addresses in the ELF segment starting at `0x100000` (file offset `0x100`).

| Address | Observation |
| --- | --- |
| `0x17410C`, `0x1743D8`, `0x1389A8` | The stick and directional-button paths write signed direction bytes at `+0xA14` and `+0xA15`. The update reads both and computes two separate terms. A modifier redirects horizontal input to `+0xA16`. |
| `0x143C94` to `0x143D68` | The update multiplies motion components by a common time step and accumulates them at `+0xA24` or at `+0xA1C` and `+0xA20`. |
| `0x137780`, `0x143D5C`, `0x143D94` | The classifier compares signed angles with a fraction of π (0.95 or 0.85 at these call sites). Crossing a threshold consumes a half-turn and clears the competing accumulators. |
| `0x137460`, `0x137490`, `0x137600`, `0x143DA8` | The game records up to 48 events at `+0xAAC`, combines matching adjacent events, computes a score and stores it at `+0xA28`. It then clears the angles and event count. |
| `0x1AFD6C`, `0x1ECF40` | A separate lookup selects a stunt message from a table of 20 string pointers. |

These paths support handling both directions in one update and measuring rotation over time. The static analysis leaves the PS2 score-to-boost conversion unresolved. The mod uses MC3's analog input, a 1.35× multiplier, one native burst per full turn, and one more for unused angles totaling at least 360° when either exceeds 180°. Rewards require an upright landing. Those are choices for this mod.
