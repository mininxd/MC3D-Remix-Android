---
title: Installation & game files
description: Check your Android device, install the APK, and import your own copy of the Xbox game.
section: guide
---

## Device requirements

| Requirement | Minimum |
| --- | --- |
| Android | Android 10 (API 29) or newer |
| CPU | 64-bit ARM, `arm64-v8a` |
| GPU | Vulkan 1.1 support |
| Game data | Your own original Xbox copy of Midnight Club 3: DUB Edition Remix |
| Controls | Touchscreen, Xbox controller, or Bluetooth gamepad |

A physical controller is recommended, but touchscreen driving and menu controls are built in.

## Install the APK

Download the APK from [GitHub Releases](https://github.com/mininxd/MC3D-Remix-Android/releases), transfer it to your Android device if necessary, and open it to install.

Allow the installation source in Android’s settings if the operating system asks. Launch **MC3D Remix** after installation.

## Allow storage access

Grant **All files access** (`Manage External Storage`) when prompted. The port needs access to its game data directory:

```text
/storage/emulated/0/mc3dr/
```

`/sdcard/mc3dr/` is the equivalent shared-storage path.

## Import your game

On first launch, choose **Import .ISO** and select your own `.iso` or `.xiso` from device storage. The setup flow extracts the game data automatically.

If you already have an extracted game folder, place its contents in the game data directory. The files should include `default.xbe`, `assets_x.dat`, and the remaining files from your game copy, rather than another enclosing folder.

Some versions of the setup screen also show **Download Data**. This website does not host or link to copyrighted game data; you remain responsible for providing a legal game copy.

## Verify files

Open **Main Menu > Options > Verify Files** if the game reports missing assets or fails to start. This checks game assets without changing your saved game options.

If storage access was denied, grant it in Android’s application settings before trying verification again. See [missing-file troubleshooting](/guide/troubleshooting#game-fails-to-boot-or-reports-missing-assets).

## Configure your first drive

Connect your controller before driving, or use the built-in touch HUD. Continue with [controls & quick chat](/guide/controls) and [graphics & audio](/guide/audio-graphics).
