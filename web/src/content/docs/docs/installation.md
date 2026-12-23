---
title: Install MCDK
description: Install mcdk and its mc3dk alias without cloning the game repository or running Python commands yourself.
section: sdk
---

## Install from GitHub

Install both commands with one line. No Git clone is required:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash
```

This downloads the project’s installer from GitHub and runs it with Bash. It installs **`mcdk`** and **`mc3dk`**, equivalent commands for the same SDK. You can [read the installer](https://github.com/mininxd/MC3D-Remix-Android/blob/main/install_sdk.sh) first.

### Download before running (optional)

If you want to inspect a local copy before executing it:

```bash
curl -fL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh -o install_sdk.sh
bash install_sdk.sh
```

## What the installer handles

The installer downloads the SDK tools, editor definitions, and examples into their own directory. It reuses a compatible Python runtime or downloads a private one on supported Linux and macOS systems. In Termux, it can install Python through `pkg` when needed.

You do not need to manage Python scripts, run `pip`, or keep a Git checkout. The SDK still uses Python internally; the installed `mcdk` command handles it for you.

Use a Bash-compatible terminal on Linux, macOS, or Termux. On Windows, use WSL. Network access is needed for the initial downloads. Automatic private-runtime installation supports 64-bit Intel/AMD and ARM64 Linux/macOS; other systems need a compatible Python runtime already available.

The download needs `curl` or `wget`. A private-runtime install also uses the system’s `tar` and `sha256sum` or `shasum` to unpack and verify its download. There is no manual Python or pip setup on supported systems.

## Use mcdk or mc3dk

After installation, use the command from any directory:

```bash
mcdk --help
mcdk init "My Mod" --lua --folder my-mod --author "Your Name" -y
mcdk build my-mod -o dist/my-mod.zip
```

The alias accepts the same options and subcommands. It is installed as an executable command, not a shell-specific alias:

```bash
mc3dk --help
mc3dk build my-mod -o dist/my-mod.zip
```

If your shell cannot find either command, follow the PATH instruction printed by the installer. The default command directory is `~/.local/bin`, or `$PREFIX/bin` on Termux. No administrator access is required for the default installation.

Transfer the ZIP to Android and [import it through MC3DR Mods](/mods/install). The SDK does not build the Android game itself.

## Where the SDK is installed

```bash
mcdk sdk-path
```

This prints the directory containing the tools, `mc3.d.ts`, `mc3_types.lua`, and `examples/`. A fresh installation defaults to `~/.local/share/mcdk`, or `mcdk` under your configured `XDG_DATA_HOME`. Set `MCDK_HOME` or use `--sdk-dir` to choose another location.

To choose different locations when installing:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash -s -- --dir "$HOME/.local/bin" --sdk-dir "$HOME/.local/share/mcdk"
```

Running the installer from a full checkout also works: it copies the local SDK into the independent installation directory. The installed command does not point back to the checkout.

When updating an existing managed `mc3dr` SDK, the installer can reuse its old directory so private-runtime paths remain valid. It installs `mcdk` and `mc3dk` and removes the old launcher only when it belongs to that managed installation. The Android game’s `mc3dr/` data directory and the runtime’s `mc3.*` API names do not change.

## TypeScript setup

Lua mods work with the installed SDK alone. TypeScript authors additionally need Node.js and npm for TypeScriptToLua:

```bash
mcdk init "My TS Mod" --ts --folder my-ts-mod --author "Your Name" -y
cd my-ts-mod
npm install
mcdk build .
```

The scaffold includes `mc3.d.ts` and the TypeScript compiler configuration. See [TypeScript](/docs/typescript) for compiler behavior and runtime limitations.

## Editor completion

TypeScript projects receive their definitions during `mcdk init --ts`.

For Lua, use Lua Language Server and reference `mc3_types.lua` from the directory printed by `mcdk sdk-path`. This is optional editor assistance, not a requirement to create or package a mod. Do not execute the definition file in-game.

Lua 5.4’s `luac` is also optional. If it is available, validation uses it to check Lua syntax; otherwise it reports that this optional check was skipped.

## Update or uninstall

Download and run the installer again to update. It resolves the chosen GitHub revision once so all downloaded SDK files come from the same commit. Use `--ref` to select a branch, tag, or commit:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash -s -- --ref main
```

To remove the default installed SDK and both command launchers:

```bash
curl -fsSL https://raw.githubusercontent.com/mininxd/MC3D-Remix-Android/main/install_sdk.sh | bash -s -- --uninstall
```

To uninstall without downloading again, use the saved installer: `bash "$(mcdk sdk-path)/install_sdk.sh" --uninstall`.

If you used custom directories, pass the same `--sdk-dir` and `--dir` options. Uninstall only accepts a directory marked as managed by this installer. Keep your own mod projects outside that installation directory; uninstall removes the installed tools, examples, and private runtime, not projects stored elsewhere.

Continue with [your first mod](/docs/first-mod).
