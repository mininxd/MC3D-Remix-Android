#!/usr/bin/env python3
"""Validate an MC3D Remix Android mod folder before packaging."""

import argparse
import json
import pathlib
import shutil
import subprocess
import sys

REQUIRED_KEYS = ("mod_name", "description", "author", "version")
MAX_MANIFEST_BYTES = 256 * 1024
MAX_SCRIPT_BYTES = 512 * 1024
PNG_MAGIC = b"\x89PNG\r\n\x1a\n"


def is_safe_rel(path_str: str) -> bool:
    if not path_str or "\x00" in path_str:
        return False
    if path_str.startswith(("/", "\\")) or ":" in path_str:
        return False
    parts = path_str.replace("\\", "/").split("/")
    return ".." not in parts


def validate_mod_dir(mod_dir: pathlib.Path) -> tuple[list[str], list[str], dict]:
    errors: list[str] = []
    warnings: list[str] = []
    manifest_data: dict = {}

    if not mod_dir.is_dir():
        return [f"Mod directory does not exist: {mod_dir}"], warnings, manifest_data

    manifest_path = mod_dir / "mod_data.json"
    if not manifest_path.is_file():
        return [f"Missing required manifest: {manifest_path}"], warnings, manifest_data

    if manifest_path.stat().st_size == 0 or manifest_path.stat().st_size > MAX_MANIFEST_BYTES:
        errors.append(f"mod_data.json size must be between 1 and {MAX_MANIFEST_BYTES} bytes")
    else:
        try:
            loaded = json.loads(manifest_path.read_text(encoding="utf-8"))
            if not isinstance(loaded, dict):
                errors.append("mod_data.json root must be a JSON object")
            else:
                manifest_data = loaded
        except Exception as exc:
            errors.append(f"Invalid JSON in mod_data.json: {exc}")

    for key in REQUIRED_KEYS:
        val = manifest_data.get(key)
        if not isinstance(val, str) or not val.strip():
            errors.append(f"Missing or empty string field in mod_data.json: {key!r}")

    if "load_order" in manifest_data and not isinstance(manifest_data["load_order"], (int, float)):
        errors.append("mod_data.json 'load_order' must be a number")

    # Reject deprecated legacy keys that belong in main.lua, not mod_data.json
    for legacy_key in ("main_menu_buttons", "car_tweaks"):
        if legacy_key in manifest_data:
            warnings.append(f"mod_data.json contains ignored key {legacy_key!r}; implement behavior in main.lua using mc3.*")

    entry = manifest_data.get("entry", "main.lua")
    if not isinstance(entry, str) or not is_safe_rel(entry):
        errors.append(f"Invalid 'entry' script path: {entry!r}")
        entry = "main.lua"

    entry_path = mod_dir / entry
    has_override = (mod_dir / "override").is_dir() and any(p.is_file() for p in (mod_dir / "override").rglob("*"))

    if entry_path.is_file():
        sz = entry_path.stat().st_size
        if sz == 0 or sz > MAX_SCRIPT_BYTES:
            errors.append(f"Entry script {entry} size ({sz}) must be 1..{MAX_SCRIPT_BYTES} bytes")
        luac = shutil.which("luac5.4") or shutil.which("luac")
        if luac:
            proc = subprocess.run([luac, "-p", str(entry_path)], capture_output=True, text=True)
            if proc.returncode != 0:
                errors.append(f"Lua syntax error in {entry}: {proc.stderr.strip()}")
        else:
            warnings.append("luac not installed; skipped optional Lua syntax check")
    elif not has_override:
        warnings.append(f"No entry script ({entry}) and no files in override/ — mod will do nothing")

    icon_path = mod_dir / "icon.png"
    if icon_path.is_file():
        header = icon_path.read_bytes()[:8]
        if header != PNG_MAGIC:
            errors.append("icon.png does not have a valid PNG header")

    for p in mod_dir.rglob("*"):
        rel = p.relative_to(mod_dir).as_posix()
        if not is_safe_rel(rel):
            errors.append(f"Unsafe path in mod folder: {rel}")

    return errors, warnings, manifest_data


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate an MC3DR mod folder")
    parser.add_argument("mod_dir", help="Path to the mod directory containing mod_data.json")
    args = parser.parse_args()

    errors, warnings, data = validate_mod_dir(pathlib.Path(args.mod_dir).resolve())
    for w in warnings:
        print(f"WARN:  {w}")
    for e in errors:
        print(f"ERROR: {e}", file=sys.stderr)
    if errors:
        return 1
    print(f"OK: {data.get('mod_name', '?')} v{data.get('version', '?')} by {data.get('author', '?')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
