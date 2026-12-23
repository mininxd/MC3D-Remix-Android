---
title: Architecture & building
description: How the statically recompiled Xbox code, Android host, Vulkan renderer, audio, and mod runtime fit together.
section: project
---

## Native recompilation

MC3D Remix uses **XboxXBERecomp** to statically recompile the original Xbox game’s x86 code into ARM64-native C++. The project documentation identifies the original executable as XDK 5849 and divides the lifted game code into 64 C++ partitions.

The Android application loads the compiled native library. This is an ahead-of-time recompilation, not a CPU emulator.

## Runtime layers

| Layer | Technology | Responsibility |
| --- | --- | --- |
| Game code | XboxXBERecomp | Recompiled original game logic. |
| Graphics | Direct3D 8 to Vulkan 1.1 | Dedicated render-thread translation. |
| Audio | DirectSound mixer, OpenSL ES / AAudio | Mixing, ADPCM streams, reverb, and SPSC buffering. |
| Windowing and input | SDL3 and Android touch UI | Physical controllers and customizable touch controls. |
| Modding | Lua 5.4 and native modModel | Script hooks, asset overrides, and native meshes. |
| Multiplayer | C++ client and Rust relay | Career Cruise synchronization, race staging, and quick chat. |

## Repository map

```text
mc3dr/
  app/              Android application and mod manager
  config/           Game recompilation configuration
  generated/game/   Recompiled C++ game partitions
  native/           Android host, SDL3, Vulkan, online client
  src/d3d/          Direct3D 8 translation
  src/sound/        DirectSound mixer and audio buffering
  src/game/         Gameplay, HUD, race rooms, mod hooks
  modsdk/           Mod CLI, editor definitions, examples
  server/           Multiplayer relay
  web/              Player website and separate modding guides
```

## Build the Android APK

From the repository root:

```bash
./gradlew assembleRelease
```

The release APK is written to:

```text
app/build/outputs/apk/release/app-release.apk
```

The project’s build documentation specifies NDK 28 and CMake 3.31. Android builds are separate from the website; installing website dependencies does not build the game.

## Build a mod instead

You do not need to rebuild the Android APK to package an ordinary Lua or TypeScript mod. Install [MCDK](/docs/installation), then use [`mcdk build`](/docs/cli#build) on your mod folder. The alias `mc3dk` accepts the same commands.

## Work on this website

The website uses Vite, React, TypeScript, and plain CSS. Its mobile-first web components follow the Android mod launcher’s Miuix-style grouped rows and sheets. It does not use Kotlin/Compose to render the website.

From `web/`, install dependencies with `npm install` and start the development server with `npm run dev`. Open `http://localhost:5173`. Node.js 22.12 or newer is required.

The ordinary player pages live in `web/src/pages/`. Modding articles remain in `web/src/content/docs/docs/`, loaded only when needed. Production output goes to `web/dist/` when you choose to run `npm run build`.
