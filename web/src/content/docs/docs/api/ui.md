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

## mc3.ui.banner

```lua
mc3.ui.banner(title, subtitle, duration_sec, title_argb, subtitle_argb)
```

| Parameter | Type | Default / meaning |
| --- | --- | --- |
| `title` | String | Main banner text. |
| `subtitle` | Optional string | Secondary text. |
| `duration_sec` | Optional number | `4.0` seconds; documented range `0.5..15.0`. |
| `title_argb` | Optional integer | Title ARGB color, default `0xFFF6C84C`. |
| `subtitle_argb` | Optional integer | Subtitle ARGB color, default `0xFFFFFFFF`. |

Draws a centered native MC3 HUD banner during gameplay, using the game’s bitmap font. No return value is documented. This is separate from an Android dialog or toast.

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

For example, after collecting an item in a twelve-item mod:

```lua
local shown = mc3.ui.collectible_splash(1, 12)
if not shown then
    mc3.log("Collectible splash was not available")
end
```

See the repository’s [extra-collectibles example](/docs/examples#extra-collectibles) for a complete gameplay use.
