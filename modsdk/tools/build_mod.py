#!/usr/bin/env python3
"""Validate and package an MC3D Remix Android mod folder into an installable .zip."""

import argparse
import hashlib
import pathlib
import sys
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from validate_mod import validate_mod_dir  # noqa: E402

SKIP_NAMES = {".DS_Store", "Thumbs.db", ".disabled", ".seeded"}
SKIP_DIRS = {"__MACOSX", ".git", "__pycache__"}


def should_skip(rel_parts: tuple[str, ...]) -> bool:
    if any(part in SKIP_DIRS for part in rel_parts):
        return True
    if rel_parts[-1] in SKIP_NAMES:
        return True
    if rel_parts[-1].endswith(".tmp"):
        return True
    return False


def main() -> int:
    parser = argparse.ArgumentParser(description="Package an MC3DR mod folder into a .zip")
    parser.add_argument("mod_dir", help="Path to the mod directory containing mod_data.json")
    parser.add_argument("-o", "--output", default="", help="Output .zip file path")
    parser.add_argument("--folder-name", default="", help="Top-level folder name inside the zip (defaults to mod_dir name)")
    parser.add_argument("--flat", action="store_true", help="Put mod_data.json directly at the zip root")
    parser.add_argument("--skip-validate", action="store_true", help="Skip validation checks")
    args = parser.parse_args()

    mod_dir = pathlib.Path(args.mod_dir).resolve()
    if not args.skip_validate:
        errors, warnings, manifest = validate_mod_dir(mod_dir)
        for w in warnings:
            print(f"WARN:  {w}")
        for e in errors:
            print(f"ERROR: {e}", file=sys.stderr)
        if errors:
            return 1
    else:
        manifest = {}

    folder_name = args.folder_name or mod_dir.name
    if args.output:
        out_zip = pathlib.Path(args.output).resolve()
    else:
        slug = folder_name.lower().replace(" ", "-")
        out_zip = pathlib.Path.cwd() / "dist" / f"{slug}.zip"

    out_zip.parent.mkdir(parents=True, exist_ok=True)

    packed: list[tuple[str, int]] = []
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for file_path in sorted(mod_dir.rglob("*")):
            if not file_path.is_file():
                continue
            rel = file_path.relative_to(mod_dir)
            if should_skip(rel.parts):
                continue
            arc_name = rel.as_posix() if args.flat else f"{folder_name}/{rel.as_posix()}"
            zf.write(file_path, arcname=arc_name)
            packed.append((arc_name, file_path.stat().st_size))

    digest = hashlib.sha256(out_zip.read_bytes()).hexdigest()
    name = manifest.get("mod_name", folder_name)
    ver = manifest.get("version", "")
    print(f"Built: {out_zip} ({out_zip.stat().st_size} bytes)")
    if ver:
        print(f"Mod:   {name} v{ver}")
    print(f"SHA256:{digest}")
    print("Files:")
    for arc_name, size in packed:
        print(f"  - {arc_name} ({size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
