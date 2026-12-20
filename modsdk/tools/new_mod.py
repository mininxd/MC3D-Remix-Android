#!/usr/bin/env python3
"""Scaffold a new MC3D Remix Android Lua 5.4 mod project."""

import argparse
import json
import pathlib
import re
import sys


def sanitize_folder(name: str) -> str:
    cleaned = re.sub(r'[\\/:*?"<>|\x00-\x1f]', " ", name).strip()
    cleaned = re.sub(r"\s+", " ", cleaned).lstrip(". ")
    if not cleaned or cleaned in {".", ".."}:
        raise ValueError(f"Invalid mod folder name: {name!r}")
    return cleaned[:64].strip()


def main() -> int:
    parser = argparse.ArgumentParser(description="Create a new MC3DR Lua mod project")
    parser.add_argument("name", help="Display name of the mod (e.g. 'Nitro Boost')")
    parser.add_argument("--author", default="Mod Author", help="Author name")
    parser.add_argument("--version", default="1.0.0", help="Mod version")
    parser.add_argument("--description", default="A custom mod for MC3D Remix Android.", help="Short description")
    parser.add_argument("--out", default=".", help="Parent directory where the mod folder will be created")
    parser.add_argument("--folder", default="", help="Optional custom folder name")
    args = parser.parse_args()

    folder = sanitize_folder(args.folder or args.name.lower())
    target = pathlib.Path(args.out).resolve() / folder
    if target.exists():
        print(f"ERROR: Target already exists: {target}", file=sys.stderr)
        return 1

    (target / "override").mkdir(parents=True, exist_ok=True)

    manifest = {
        "mod_name": args.name,
        "description": args.description,
        "author": args.author,
        "version": args.version,
    }
    (target / "mod_data.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    entry_lua = f"""-- {args.name} ({args.version}) by {args.author}
-- Built with the MC3D Remix Android Modding SDK (Lua 5.4).

mc3.log("Loaded " .. mc3.mod.name() .. " v" .. mc3.mod.version())

mc3.on("init", function()
    mc3.log("Initialized in " .. mc3.mod.dir())
end)

mc3.menu.add_button("{args.name}", function()
    mc3.ui.dialog(mc3.mod.name(), "Running from " .. mc3.mod.folder() .. "/main.lua")
end)
"""
    (target / "main.lua").write_text(entry_lua, encoding="utf-8")

    print(f"Created mod scaffold: {target}")
    print("  - mod_data.json")
    print("  - main.lua")
    print("  - override/ (optional disc asset overrides)")
    print(f"\nNext steps:\n  python3 modsdk/tools/build_mod.py \"{target}\" -o \"{folder}.zip\"")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
