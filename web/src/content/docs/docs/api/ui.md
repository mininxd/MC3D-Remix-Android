---
title: Native UI
description: Android dialogs and toasts, in-game HUD banners, and the native collectible splash.
section: sdk
---

## mc3.ui.dialog

```lua
mc3.ui.dialog(title, message)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `title` | String | Dialog title. |
| `message` | Optional string | Dialog body. |

Displays a native Android alert dialog. No return value is documented.

```lua
mc3.ui.dialog("My Mod", "The mod loaded successfully.")
```

## mc3.ui.toast

```lua
mc3.ui.toast(message)
```

`message` is a string. Shows a short Android toast notification. No return value is documented. Use it for brief feedback rather than a blocking explanation.

## mc3.ui.text (SDK 1.3)

```lua
mc3.ui.text("+1 SPIN", "center", 2, 0xFFFFFFFF)
mc3.ui.text("LAP 2", "Left")
mc3.ui.text("FINAL LAP", "Right")
```

`mc3.ui.text(message, position, duration_sec, argb)` draws one line with the game’s HUD font. The last three arguments are optional. Position accepts `left`, `center`, or `right`, including `Left`, `Center`, and `Right`. It defaults to center, two seconds, and white. Duration is clamped to 0.5 to 15 seconds. An invalid position raises a Lua error.

Each position holds one message or banner. A new call updates that position and restarts its timer. Pass an empty message to clear it. Use short ASCII labels, especially when showing more than one at once. The HUD keeps up to 64 bytes for the title and 72 for a subtitle.

## mc3.ui.banner

```lua
mc3.ui.banner(title, subtitle, duration_sec, title_argb, subtitle_argb, position)
```

| Parameter | Type | Default / meaning |
| --- | --- | --- |
| `title` | String | Main banner text. |
| `subtitle` | Optional string | Secondary text. |
| `duration_sec` | Optional number | `4.0` seconds; documented range `0.5..15.0`. |
| `title_argb` | Optional integer | Title ARGB color, default `0xFFF6C84C`. |
| `subtitle_argb` | Optional integer | Subtitle ARGB color, default `0xFFFFFFFF`. |

Draws a two-line gameplay banner with the game’s bitmap font. The optional sixth argument `position` accepts the same values as `mc3.ui.text` and defaults to center. Existing five-argument calls still work.

An illustrative gameplay notification:

```lua
mc3.ui.banner("COLLECTIBLE FOUND", "One step closer", 4.0)
```

## mc3.ui.collectible_splash

```lua
local shown = mc3.ui.collectible_splash(count_or_text, total)
```

| Parameter | Type | Meaning |
| --- | --- | --- |
| `count_or_text` | Integer or string | Collected count for the localized format, or custom text. |
| `total` | Optional integer | Total collectible count when using the numeric form. |

Returns a **boolean** indicating whether the native `hudSplashManager` collectible splash was shown. Use the numeric form for the game’s localized collectible format, or supply a custom message.

For the centered pickup effect, pass a short custom message such as `mc3.ui.collectible_splash("+1 SPIN")`. If the splash manager is unavailable, the runtime queues a centered banner and returns `false`. You can also use the localized counter:

```lua
local shown = mc3.ui.collectible_splash(1, 12)
if not shown then
    mc3.log("Collectible splash was not available")
end
```

See the repository’s [extra-collectibles example](/docs/examples#extra-collectibles) for a complete gameplay use.
