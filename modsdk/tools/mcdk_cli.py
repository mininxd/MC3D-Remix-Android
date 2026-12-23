#!/usr/bin/env python3
"""MCDK command-line tools, available as mcdk and mc3dk."""

import argparse
import json
import pathlib
import re
import shutil
import subprocess
import sys

SDK_DIR = pathlib.Path(__file__).resolve().parent.parent
TOOLS_DIR = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS_DIR))


def sanitize_folder(name: str) -> str:
    cleaned = re.sub(r'[\\/:*?"<>|\x00-\x1f]', " ", name).strip()
    cleaned = re.sub(r"\s+", " ", cleaned).lstrip(". ")
    if not cleaned or cleaned in {".", ".."}:
        raise ValueError(f"Invalid mod folder name: {name!r}")
    return cleaned[:64].strip()


def prompt_value(label: str, default: str, non_interactive: bool) -> str:
    if non_interactive or not sys.stdin.isatty():
        return default
    raw = input(f"{label} ({default}): ").strip()
    return raw if raw else default


def cmd_init(args: argparse.Namespace) -> int:
    cwd_name = pathlib.Path(args.out).resolve().name
    default_name = args.name or ("My Mod" if cwd_name in {"", "/"} else cwd_name.replace("-", " ").title())

    name = prompt_value("mod_name", default_name, args.yes) if not args.name else args.name
    version = prompt_value("version", args.version, args.yes) if not args.yes else args.version
    description = prompt_value("description", args.description, args.yes) if not args.yes else args.description
    author = prompt_value("author", args.author, args.yes) if not args.yes else args.author

    lang = args.lang
    if args.ts:
        lang = "ts"
    elif args.lua:
        lang = "lua"
    elif not lang:
        ans = prompt_value("language [lua/ts]", "lua", args.yes).lower()
        lang = "ts" if ans in {"ts", "typescript"} else "lua"

    if args.in_place:
        target = pathlib.Path(args.out).resolve()
    else:
        folder = sanitize_folder(args.folder or name.lower())
        target = pathlib.Path(args.out).resolve() / folder

    if (target / "metadata.json").exists() and not args.force:
        print(f"ERROR: metadata.json already exists in {target} (use --force to overwrite)", file=sys.stderr)
        return 1

    target.mkdir(parents=True, exist_ok=True)
    (target / "override").mkdir(parents=True, exist_ok=True)

    metadata = {
        "mod_name": name,
        "description": description,
        "author": author,
        "version": version,
        "entry": "main.lua",
    }
    (target / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n", encoding="utf-8")

    created_files = ["metadata.json", "override/"]
    if lang == "ts":
        main_ts = f"""// {name} ({version}) by {author}
// Compiled to main.lua via TypeScriptToLua (zero JS runtime overhead in-game).

let clicks = 0;

mc3.log(`Loaded ${{mc3.mod.name()}} v${{mc3.mod.version()}} from ${{mc3.mod.dir()}}`);

mc3.on("init", () => {{
  mc3.log(`SDK initialized for ${{mc3.mod.folder()}}`);
}});

mc3.menu.add_button({json.dumps(name)}, () => {{
  clicks += 1;
  mc3.ui.dialog(
    mc3.mod.name(),
    `Hello from main.ts (compiled to main.lua)!\\nPressed ${{clicks}} time(s).`,
  );
}});
"""
        (target / "main.ts").write_text(main_ts, encoding="utf-8")
        created_files.append("main.ts")

        # Copy mc3.d.ts so TypeScript autocomplete works immediately out of the box
        dts_src = SDK_DIR / "mc3.d.ts"
        if dts_src.is_file():
            shutil.copy2(dts_src, target / "mc3.d.ts")
            created_files.append("mc3.d.ts")

        tsconfig = {
            "compilerOptions": {
                "target": "ESNext",
                "lib": ["ESNext"],
                "moduleResolution": "node",
                "strict": True,
                "types": [],
                "outDir": ".",
            },
            "tstl": {
                "luaTarget": "5.4",
                "noImplicitSelf": True,
                "sourceMapTraceback": False,
            },
            "include": ["main.ts", "mc3.d.ts"],
        }
        (target / "tsconfig.json").write_text(json.dumps(tsconfig, indent=2) + "\n", encoding="utf-8")
        created_files.append("tsconfig.json")

        pkg = {
            "name": re.sub(r"[^a-z0-9-]+", "-", name.lower()).strip("-") or "mcdk-mod",
            "version": version,
            "description": description,
            "private": True,
            "scripts": {
                "compile": "tstl",
                "build": "mcdk build .",
            },
            "devDependencies": {
                "typescript": "^5.7.0",
                "typescript-to-lua": "^1.29.0",
            },
        }
        (target / "package.json").write_text(json.dumps(pkg, indent=2) + "\n", encoding="utf-8")
        created_files.append("package.json")
    else:
        main_lua = f"""-- {name} ({version}) by {author}
-- Runs inside MC3D Remix Android's embedded Lua 5.4 runtime.

local clicks = 0

mc3.log("Loaded " .. mc3.mod.name() .. " v" .. mc3.mod.version() .. " from " .. mc3.mod.dir())

mc3.on("init", function()
    mc3.log("SDK initialized for " .. mc3.mod.folder())
end)

mc3.menu.add_button({json.dumps(name)}, function()
    clicks = clicks + 1
    mc3.ui.dialog(
        mc3.mod.name(),
        "Hello from main.lua!\\nPressed " .. tostring(clicks) .. " time(s)."
    )
end)
"""
        (target / "main.lua").write_text(main_lua, encoding="utf-8")
        created_files.append("main.lua")

    print(f"Initialized MCDK {lang.upper()} mod in: {target}")
    for f in created_files:
        print(f"  + {f}")
    if lang == "ts":
        print("\nNext steps:")
        print(f"  cd \"{target}\"")
        print("  npm install")
        print("  mcdk build .")
    else:
        print("\nNext steps:")
        print(f"  mcdk build \"{target}\"")
    return 0


def cmd_validate(args: argparse.Namespace) -> int:
    from validate_mod import main as validate_main
    sys.argv = ["validate_mod.py", args.mod_dir]
    return validate_main()


def cmd_build(args: argparse.Namespace) -> int:
    from build_mod import main as build_main
    argv = ["build_mod.py", args.mod_dir]
    if args.output:
        argv += ["-o", args.output]
    if args.folder_name:
        argv += ["--folder-name", args.folder_name]
    if args.flat:
        argv += ["--flat"]
    if args.skip_validate:
        argv += ["--skip-validate"]
    if args.no_convert_obj:
        argv += ["--no-convert-obj"]
    sys.argv = argv
    return build_main()


def cmd_convert_obj(args: argparse.Namespace) -> int:
    from obj_to_mesh import main as convert_main
    argv = [args.input]
    if args.output:
        argv += ["-o", args.output]
    if args.scale != 1.0:
        argv += ["--scale", str(args.scale)]
    if args.center:
        argv += ["--center"]
    return convert_main(argv)


def cmd_sdk_path(_args: argparse.Namespace) -> int:
    print(SDK_DIR)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        prog="mcdk",
        description="MCDK: MC3D Remix Android Modding SDK (alias: mc3dk)",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_path = sub.add_parser("sdk-path", help="Print the installed SDK directory (definitions and examples)")
    p_path.set_defaults(func=cmd_sdk_path)

    p_init = sub.add_parser("init", help="Initialize a new mod project (metadata.json + main.lua or main.ts)")
    p_init.add_argument("name", nargs="?", default="", help="Mod display name")
    p_init.add_argument("--author", default="-", help="Author name")
    p_init.add_argument("--version", default="1.0.0", help="Mod version")
    p_init.add_argument("--description", default="A custom mod for MC3D Remix Android.", help="Short description")
    p_init.add_argument("--lang", choices=["lua", "ts"], default="", help="Language: lua or ts")
    p_init.add_argument("--ts", action="store_true", help="Scaffold a TypeScript mod (compiles to Lua 5.4)")
    p_init.add_argument("--lua", action="store_true", help="Scaffold a Lua 5.4 mod")
    p_init.add_argument("--out", default=".", help="Output parent directory (or target directory with --in-place)")
    p_init.add_argument("--folder", default="", help="Custom folder name")
    p_init.add_argument("--in-place", action="store_true", help="Generate files directly inside --out / current dir")
    p_init.add_argument("--force", action="store_true", help="Overwrite existing metadata.json")
    p_init.add_argument("-y", "--yes", action="store_true", help="Accept defaults without prompting")
    p_init.set_defaults(func=cmd_init)

    p_val = sub.add_parser("validate", help="Validate metadata.json, entry script, icon.png, and paths")
    p_val.add_argument("mod_dir", nargs="?", default=".", help="Mod project directory")
    p_val.set_defaults(func=cmd_validate)

    p_build = sub.add_parser("build", help="Compile (if TypeScript), validate, and package mod into .zip")
    p_build.add_argument("mod_dir", nargs="?", default=".", help="Mod project directory")
    p_build.add_argument("-o", "--output", default="", help="Output .zip path")
    p_build.add_argument("--folder-name", default="", help="Top-level folder name inside zip")
    p_build.add_argument("--flat", action="store_true", help="Put metadata.json at zip root")
    p_build.add_argument("--skip-validate", action="store_true", help="Skip validation")
    p_build.add_argument("--no-convert-obj", action="store_true", help="Do not auto-convert .obj files to .mesh")
    p_build.set_defaults(func=cmd_build)

    p_conv = sub.add_parser("convert-obj", help="Convert Wavefront .obj (+ .mtl) into native MC3 .mesh")
    p_conv.add_argument("input", help="Input .obj file path")
    p_conv.add_argument("-o", "--output", default="", help="Output .mesh file path")
    p_conv.add_argument("--scale", type=float, default=1.0, help="Uniform coordinate scale factor")
    p_conv.add_argument("--center", action="store_true", help="Center mesh vertices around bounding box origin")
    p_conv.set_defaults(func=cmd_convert_obj)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
