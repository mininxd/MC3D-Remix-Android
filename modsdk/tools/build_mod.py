#!/usr/bin/env python3
"""Compile (if TypeScript), validate, and package an MC3D Remix Android mod into a .zip."""

import argparse
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys
import zipfile

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from obj_to_mesh import convert_obj_to_mesh  # noqa: E402
from validate_mod import validate_mod_dir  # noqa: E402

SKIP_NAMES = {
    ".DS_Store",
    "Thumbs.db",
    ".disabled",
    ".seeded",
    "save.dat",
    "saves.dat",
    "package.json",
    "package-lock.json",
    "tsconfig.json",
    "mc3.d.ts",
}
SKIP_DIRS = {"__MACOSX", ".git", "__pycache__", "node_modules", "dist"}


def should_skip(rel_parts: tuple[str, ...]) -> bool:
    if any(part in SKIP_DIRS for part in rel_parts):
        return True
    name = rel_parts[-1]
    if len(rel_parts) == 1 and re.fullmatch(r"appearance-[0-9]{1,10}\.dat", name):
        return True
    if name in SKIP_NAMES or name.endswith((".tmp", ".ts", ".map")):
        return True
    return False


def maybe_compile_typescript(mod_dir: pathlib.Path) -> None:
    main_ts = mod_dir / "main.ts"
    if not main_ts.is_file():
        return
    tstl = shutil.which("tstl")
    local_tstl = mod_dir / "node_modules" / ".bin" / "tstl"
    if local_tstl.is_file():
        cmd = [str(local_tstl)]
    elif tstl:
        cmd = [tstl]
    else:
        npx = shutil.which("npx")
        if not npx:
            raise RuntimeError(
                "TypeScript mod detected (main.ts), but TypeScriptToLua (tstl) is not installed.\n"
                "Run: npm install -D typescript typescript-to-lua"
            )
        cmd = [npx, "--no-install", "tstl"]
    print(f"Compiling TypeScript -> Lua 5.4 in {mod_dir} ...")
    res = subprocess.run(cmd, cwd=str(mod_dir), capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"TypeScript compilation failed:\n{res.stdout}\n{res.stderr}".strip())


def main() -> int:
    parser = argparse.ArgumentParser(description="Package an MC3DR mod folder into a .zip")
    parser.add_argument("mod_dir", help="Path to the mod directory containing metadata.json")
    parser.add_argument("-o", "--output", default="", help="Output .zip file path")
    parser.add_argument("--folder-name", default="", help="Top-level folder name inside the zip (defaults to mod_dir name)")
    parser.add_argument("--flat", action="store_true", help="Put metadata.json directly at the zip root")
    parser.add_argument("--skip-validate", action="store_true", help="Skip validation checks")
    parser.add_argument("--no-convert-obj", action="store_true", help="Skip automatic .obj -> .mesh conversion")
    args = parser.parse_args()

    mod_dir = pathlib.Path(args.mod_dir).resolve()
    try:
        maybe_compile_typescript(mod_dir)
    except RuntimeError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    if not args.no_convert_obj:
        for obj_file in sorted(mod_dir.rglob("*.obj")):
            mesh_file = obj_file.with_suffix(".mesh")
            if not mesh_file.is_file() or obj_file.stat().st_mtime > mesh_file.stat().st_mtime:
                try:
                    info = convert_obj_to_mesh(obj_file, mesh_file)
                    print(
                        f"Converted OBJ -> MC3 mesh: {mesh_file.relative_to(mod_dir)} "
                        f"({info['verts']} verts, {info['triangles']} tris, {info['materials']} mtls)"
                    )
                except Exception as exc:
                    print(f"WARN:  could not convert {obj_file.name}: {exc}")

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
