---
title: Example mods
description: Read and package the SDK’s Hello World and native collectible examples.
section: sdk
---

The installed SDK includes examples. You can also [read their source on GitHub](https://github.com/mininxd/MC3D-Remix-Android/tree/main/modsdk/examples). These mods are not bundled in the APK.

## Hello World

[`modsdk/examples/hello-world`](https://github.com/mininxd/MC3D-Remix-Android/tree/main/modsdk/examples/hello-world) demonstrates:

- Reading the mod’s name, author, version, and directory.
- Registering `init` and `main_menu` callbacks.
- Adding a **Hello World** menu button.
- Keeping a click count in Lua and displaying it in a native Android dialog.

Build the installed example from any directory:

```bash
mcdk build "$(mcdk sdk-path)/examples/hello-world" -o dist/hello-world.zip
```

For a smaller walkthrough of the same APIs, follow [your first mod](/docs/first-mod).

## Extra collectibles

[`modsdk/examples/extra-collectibles`](https://github.com/mininxd/MC3D-Remix-Android/tree/main/modsdk/examples/extra-collectibles) contains a Tokyo collectible mod, including its Lua script, manifest, OBJ, MTL, native mesh, and icon.

The example places twelve native collectibles and awards an additional motorcycle nitro bottle. Read its source to see how it tracks collection, spawns native effects, and uses the game’s collectible UI.

```bash
mcdk build "$(mcdk sdk-path)/examples/extra-collectibles" -o dist/extra-collectibles.zip
```

Related reference pages:

- [Meshes & 3D objects](/docs/assets/meshes)
- [`mc3.world`](/docs/api/world)
- [`mc3.ui.collectible_splash()`](/docs/api/ui#mc3uicollectible_splash)
- [`mc3.car.set_bike_nos_bonus()`](/docs/api/car#mc3carset_bike_nos_bonus)

## Install an example

Transfer the ZIP to Android, open **MC3DR Mods**, import the package, enable it, and choose **Save & Launch**.

Enable one example at a time while learning. If a mod does not appear, follow [debugging](/docs/debugging) before changing the sample’s behavior.
