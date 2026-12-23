---
title: CLI reference
description: Scaffold projects, convert OBJ assets, validate mod folders, and build installable ZIP packages.
section: sdk
---

Run `mcdk` to show help. `mcdk -h` and `mcdk --help` show the same help; append `-h` to a subcommand for its options, such as `mcdk build -h`. The alias `mc3dk` accepts the same commands.

## sdk-path

```bash
mcdk sdk-path
```

Prints the installed SDK directory, containing its editor definitions and example mods. Use it to locate those files without knowing the installation path in advance.

## init

```bash
mcdk init
```

Starts interactive setup for the mod name, version, description, author, language, and project folder. Use the options below when you want to supply those values directly or automate setup.

| Option | Behavior |
| --- | --- |
| Positional name | Mod display name; otherwise prompted during interactive setup. Non-interactive setup derives it from the output directory. |
| `--lua` / `--ts` | Select a Lua or TypeScript scaffold. |
| `--lang lua` / `--lang ts` | Alternative language selection. |
| `--author` | Author attribution; defaults to `-`. |
| `--version` | Manifest version; defaults to `1.0.0`. |
| `--description` | Short manifest description. |
| `--out` | Output parent directory; defaults to the current directory. |
| `--folder` | Project folder name; otherwise prompted during interactive setup, with the lowercase mod name as the default. |
| `--in-place` | Write directly inside `--out` instead of a new child folder. |
| `-y`, `--yes` | Accept defaults without interactive prompts. |
| `--force` | Allow overwriting an existing scaffold. Use with care. |

Without `--folder`, the default folder name is the lowercase display name with invalid path characters removed. Spaces are preserved; quote such paths in subsequent commands.

## convert-obj

```bash
mcdk convert-obj model.obj -o model.mesh --scale 1.0 --center
```

Converts a Wavefront `.obj` and its referenced `.mtl` into native MC3 ASCII `version: 1.10` `.mesh` data.

| Option | Behavior |
| --- | --- |
| Input path | Required `.obj` path. |
| `-o`, `--output` | Output mesh path; defaults to the input name with `.mesh`. |
| `--scale` | Uniform coordinate scale; defaults to `1.0`. |
| `--center` | Center vertices around their bounding-box origin. |

See [meshes & 3D objects](/docs/assets/meshes) for materials and runtime loading.

## validate

```bash
mcdk validate my-mod
```

The mod directory defaults to `.`. Validation checks:

- A JSON-object manifest and its required non-empty fields.
- Manifest size, safe entry paths, and entry-script size when a script exists.
- Lua syntax when `luac5.4` or `luac` is available.
- A PNG signature for an optional `icon.png`.
- Safe relative file paths and a `version:` prefix on `.mesh` files.

It warns about a missing script in a mod without overrides, missing pre-converted meshes, or unavailable Lua syntax checking. These checks do not execute the mod in the Android runtime or fully validate a mesh’s renderability.

For TypeScript, use `build` to compile before validation. `validate` does not compile `main.ts` itself.

## build

```bash
mcdk build my-mod -o dist/my-mod.zip
```

The build command compiles TypeScript if `main.ts` exists, converts missing or stale meshes beside `.obj` files, validates the mod, and creates a ZIP. Compiler or validation errors stop packaging; asset-conversion failures are reported as warnings, so inspect the output.

| Option | Behavior |
| --- | --- |
| Mod directory | Defaults to `.`. |
| `-o`, `--output` | ZIP path; defaults to `dist/<folder-slug>.zip` relative to the current working directory. |
| `--folder-name` | Override the top-level folder name inside the archive. |
| `--flat` | Put files directly at the ZIP root. |
| `--skip-validate` | Bypass validation; not recommended for distributed mods. |
| `--no-convert-obj` | Skip automatic OBJ-to-mesh conversion. |

Automatic stale-mesh detection compares the OBJ and mesh timestamps. If only the `.mtl` changed, explicitly reconvert the OBJ before packaging.

## Packaged files

The packager includes runtime scripts and assets, excluding development directories and files such as:

- `node_modules/`, `.git/`, `__pycache__/`, `dist/`, and `__MACOSX/`.
- `package.json`, `package-lock.json`, `tsconfig.json`, and `mc3.d.ts`.
- Files ending in `.ts`, `.map`, or `.tmp`.
- `.DS_Store`, `Thumbs.db`, `.disabled`, and `.seeded`.

Keep unrelated private files out of your mod directory. The packager is not a general-purpose secret scrubber.
