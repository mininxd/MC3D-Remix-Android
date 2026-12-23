---
title: Asset overrides
description: Replace matching Xbox disc-file reads with mod-owned files under override/.
section: sdk
---

## Mirror the disc path

Files inside a mod’s `override/` directory replace matching `D:\` Xbox disc reads. Matching is case-insensitive.

The SDK documents this example layout:

```text
my-mod/
  metadata.json
  override/
    tune/
      city/
        tokyo.dat
```

That file supplies the matching `D:\tune\city\tokyo.dat` read. This is a path-layout example, not a supplied game-data file.

## Override-only mods

A mod can contain only a valid [manifest](/docs/manifest) and override files. A Lua entry script is not required when the mod supplies asset replacements.

Package it with the same CLI:

```bash
mcdk validate my-mod
mcdk build my-mod -o dist/my-mod.zip
```

## Conflicts and load order

The manifest’s optional `load_order` defaults to `100`. Mods are scanned in ascending order; higher values win conflicts for the same overridden file.

Document which files your mod replaces so users can identify conflicts. Do not rely on an unspecified tie-break between mods with equal load order.

## Boundaries

Overrides do not replace save partitions (`U:\`, `T:\`, `Z:\`) or core system binaries. Use [`mc3.mod.save_data()`](/docs/api/mod#mc3modsave_data) for your own persistent mod data.

Only distribute assets and modifications that you have the right to share. Do not include the original game’s complete archives or binaries in a mod ZIP.
