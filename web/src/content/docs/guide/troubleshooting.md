---
title: Troubleshooting
description: Fix missing assets, audio stutter, controller issues, and common Career Cruise room problems.
section: guide
---

## Game fails to boot or reports missing assets

Check **All files access** in Android’s settings for MC3D Remix. The app needs permission to use `/storage/emulated/0/mc3dr/`.

Import your own `.iso` or `.xiso` through the first-launch setup, or check that the extracted game files are directly in the data directory. Open **Main Menu > Options > Verify Files** to check and repair missing assets without changing saved game options.

See [installation & game files](/guide/installation).

## Audio cracks or stutters

Open **Options > Audio Options** and change **Audio Engine**. Auto prioritizes SPSC OpenSL ES; try selecting OpenSL ES or AAudio explicitly to compare behavior on your device.

See [graphics & audio](/guide/audio-graphics#choose-an-audio-engine).

## Controller bindings do not match this guide

The [controls reference](/guide/controls#xbox-and-bluetooth-gamepad) shows the default layout. Check your saved remapping and deadzone settings, and verify that Android recognizes the connected controller. Touchscreen controls remain an alternative.

## Public is locked or regular players are missing

Gameplay cheats can move your session to `PublicCheat`. Turn them off to rejoin standard `Public`, or choose the same custom room name as your friends.

Host-controlled Arcade mode is an exception: it can be enabled in Public. See [cheats & fair play](/guide/cheats#public-room-rules).

## Flash Headlights creates a room instead of starting

This is the online staging flow. **Tap** to create or join a room; **hold** as host to start. A green circle or flare marks a joinable race room.

See [host or join a race](/guide/multiplayer#host-or-join-a-race).

## The Special gauge disappears in an online race

Zone changes local time and cannot run consistently across live multiplayer clients. When a joined racer has a Zone vehicle or a forced Zone special, the race disables specials and hides the gauge for everyone.

## A mod does not load

Open **MC3DR Mods**, check that the imported mod is enabled, and confirm that its ZIP contains a valid `metadata.json` and the expected Lua entry script. TypeScript must be compiled to Lua before installation.

Use the [SDK debugging guide](/docs/debugging) to check validation warnings, runtime logs, and asset paths.

## Report a reproducible problem

Use the [GitHub issue tracker](https://github.com/mininxd/MC3D-Remix-Android/issues). Include the installed release, Android version, device/GPU, what you did, what happened, and relevant logs. Say whether the issue also happens with mods and cheats disabled.

Do not attach copyrighted game files or disc images.
