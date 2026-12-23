---
title: Graphics & sound
description: Adjust the picture for your phone and try a different sound setting if you hear crackling.
section: guide
---

## Render scale

**Render Scale** changes how much detail the game draws. Lower it if driving feels slow. Menus, on-screen gauges, and the minimap stay at your screen’s normal resolution.

Change one setting at a time and drive for a moment to compare. Performance depends on your phone; these requirements do not guarantee a particular frame rate.

## Check your phone’s graphics support

Your phone must support **Vulkan 1.1**. If you are not sure, check its specifications or the [phone requirements](/help/requirements).

## Choose an audio engine

The **Audio Engine** selector is at the top of **Options > Audio Options**.

| Setting | Behavior |
| --- | --- |
| Auto | Let the game choose. It tries OpenSL ES first. |
| OpenSL ES | Try this if the current setting sounds wrong. |
| AAudio | An alternative to compare on your phone. |

If you hear crackling or stutter, switch between OpenSL ES and AAudio to see which sounds better on your phone. These are two ways the app sends sound to Android, not different sound-quality levels.

## If someone asks you for logs

Logs are messages the app records to help explain a problem. Detailed logs are off by default. Set **Display Logs** to **Debug** when collecting them for a bug report, then turn the setting back down afterward.

For a problem that persists, [see what to include in a report](/help/report). If only a mod is affected, start with [mod help](/help/fix/mod-not-working).
