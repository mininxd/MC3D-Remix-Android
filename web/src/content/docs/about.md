---
title: About & legal
description: Project background, documented engineering work, source links, and the game-file notice.
section: project
---

## About the port

MC3D Remix Android is an unofficial ARM64 port of **Midnight Club 3: DUB Edition Remix**, based on the original Xbox release. The project combines static recompilation with a native Android host, Vulkan rendering, SDL3 input, and OpenSL ES / AAudio output.

The Android port adds configurable touchscreen controls, live Career Cruise rooms, race staging, and a Lua/TypeScript modding SDK. Read [architecture & building](/development) for the technical overview.

## Documented engineering work

The project’s existing website documents the following integrations:

- Front and rear bumper preservation across native vehicle level-of-detail changes.
- Native road-height probes for staggered multiplayer starting grids.
- A synchronized pre-race preview barrier and the native waiting-for-players HUD.
- Lua 5.4 scripting, TypeScript-to-Lua compilation, and native `.mesh` rendering.
- An OpenSL ES / AAudio engine selector in Audio Options.
- A native Server Status screen with tap-to-copy User ID.
- A Verify Files screen that leaves saved game options alone.

For current release details, consult the [release notes](https://github.com/mininxd/MC3D-Remix-Android/releases), rather than treating this list as a dated changelog.

## Game files and trademarks

This project does not include copyrighted game binaries (`.xbe`), disc images (`.iso`), or game archives. You must provide your own legal copy of Midnight Club 3: DUB Edition Remix.

Game names and trademarks belong to their respective owners, including Rockstar Games and Take-Two Interactive. This is an unofficial project, not an official Rockstar Games release.

## Project links

- [Source repository](https://github.com/mininxd/MC3D-Remix-Android)
- [APK releases and release notes](https://github.com/mininxd/MC3D-Remix-Android/releases)
- [Issue tracker](https://github.com/mininxd/MC3D-Remix-Android/issues)
- [Modding SDK source and examples](https://github.com/mininxd/MC3D-Remix-Android/tree/main/modsdk)

## About this documentation

Player topics preserve the existing website’s setup, controls, multiplayer, graphics, and cheat references. SDK articles are based on the repository’s `modsdk/README.md`, CLI tools, `mc3.d.ts`, and `mc3_types.lua`.

Runtime version and API availability depend on the installed Android release. Check your release against the SDK definitions before distributing a mod.
