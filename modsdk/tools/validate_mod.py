#!/usr/bin/env python3
"""Validate an MC3D Remix Android mod folder before packaging."""

import argparse
import json
import math
import pathlib
import re
import shutil
import struct
import subprocess
import sys

REQUIRED_KEYS = ("mod_name", "description", "author", "version")
VEHICLE_CLASSES = {"Tuner", "Luxury", "Exotic", "SUV", "Muscle", "Chopper", "SportBike"}
DETAIL_STATES = {
    "always",
    "headlights",
    "tail_lights",
    "brake_lights",
    "manual",
}
VEHICLE_ID_RE = re.compile(r"^[A-Za-z0-9_.-]{1,48}$")
DETAIL_ID_RE = re.compile(r"^[A-Za-z0-9_.-]{1,32}$")
MOD_ID_RE = re.compile(r"^[a-z0-9][a-z0-9_.-]{0,63}$")
CATEGORY_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,31}$")
RIDER_ANIMATION_LIMITS = {"lean": 0.75, "turn": 0.75, "tuck": 0.5, "brake": 0.75}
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


def matching_brace(text: str, opening: int) -> int | None:
    depth = 0
    quote = ""
    escaped = False
    line_comment = False
    for index in range(opening, len(text)):
        char = text[index]
        if line_comment:
            if char == "\n":
                line_comment = False
            continue
        if quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = ""
            continue
        if char in ("'", '"'):
            quote = char
        elif char == "-" and index + 1 < len(text) and text[index + 1] == "-":
            line_comment = True
        elif char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                return index
    return None


def table_after(text: str, pattern: str, start: int = 0) -> tuple[str, int] | None:
    match = re.search(pattern + r"\s*\{", text[start:])
    if not match:
        return None
    opening = start + match.end() - 1
    closing = matching_brace(text, opening)
    if closing is None:
        return None
    return text[opening + 1:closing], closing


def top_level_tables(text: str) -> list[str]:
    tables: list[str] = []
    depth = 0
    opening = -1
    quote = ""
    escaped = False
    for index, char in enumerate(text):
        if quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = ""
            continue
        if char in ("'", '"'):
            quote = char
        elif char == "{":
            if depth == 0:
                opening = index
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0 and opening >= 0:
                tables.append(text[opening + 1:index])
                opening = -1
    return tables


def literal_field(table: str, name: str) -> str | None:
    match = re.search(r"\b" + re.escape(name) + r"\s*=\s*([\"'])(.*?)\1", table, re.DOTALL)
    return match.group(2) if match else None


def literal_number(table: str, name: str) -> float | None:
    match = re.search(
        r"\b" + re.escape(name) + r"\s*=\s*([-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?)",
        table,
    )
    if not match:
        return None
    try:
        return float(match.group(1))
    except ValueError:
        return None


def obj_features(path: pathlib.Path) -> tuple[set[str], set[str], set[str]]:
    names: set[str] = set()
    materials: set[str] = set()
    missing_uvs: set[str] = set()
    material = ""
    with path.open(encoding="utf-8", errors="replace") as obj:
        for line in obj:
            fields = line.partition("#")[0].split(maxsplit=1)
            if len(fields) != 2:
                continue
            cmd, value = fields
            if cmd in {"o", "g"}:
                names.update(value.split())
            elif cmd == "usemtl":
                material = value.strip()
            elif cmd == "f" and material:
                materials.add(material)
                if material not in missing_uvs and any(not token.partition("/")[2].partition("/")[0]
                                                      for token in value.split()):
                    missing_uvs.add(material)
    return names, materials, missing_uvs


def validate_appearance(table: str, mod_dir: pathlib.Path, materials: set[str] | None,
                        missing_uvs: set[str], check_attachment, errors: list[str], source: str) -> None:
    appearance = table_after(table, r"\bappearance\s*=")
    if not appearance:
        return
    mode = literal_field(table, "customization")
    if mode is not None and mode != "appearance":
        errors.append(f"{source}: appearance requires customization='appearance'")
    definition = appearance[0]
    channels = [literal_field(table, "paint_name"), literal_field(definition, "secondary_name"),
                literal_field(definition, "tertiary_name")]
    if materials is not None:
        for name in filter(None, channels):
            if name not in materials:
                errors.append(f"{source}: missing OBJ paint material {name!r}")
        if len(set(filter(None, channels))) != sum(bool(name) for name in channels):
            errors.append(f"{source}: paint channels must use different materials")

    def check_texture(label: str, material: str | None, texture: str | None) -> None:
        if materials is not None and material is not None and material not in materials:
            errors.append(f"{label}: missing OBJ material {material!r}")
        if texture is None:
            return
        path = mod_dir / texture
        if not is_safe_rel(texture) or ".." in texture or path.suffix != ".bgra" or not path.is_file():
            errors.append(f"{label}: invalid vehicle texture {texture!r}")
        if material in missing_uvs:
            errors.append(f"{label}: missing texture coordinates on {material!r}")

    textures = table_after(definition, r"\btextures\s*=")
    if textures:
        if re.search(r"\bbody_mesh\s*=", table):
            errors.append(f"{source}: appearance.textures requires an OBJ")
        bindings = re.findall(r'''(?:\[\s*["']([^"']+)["']\s*\]|(\w+))\s*=\s*["']([^"']*)["']''',
                              re.sub(r"--[^\n]*", "", textures[0]))
        if len(bindings) > 256:
            errors.append(f"{source}: maximum is 256 base textures")
        for quoted, key, path in bindings:
            check_texture(f"{source}: base texture", quoted or key, path)
    options = table_after(definition, r"\boptions\s*=")
    if not options:
        return
    rows = top_level_tables(options[0])
    if len(rows) > 64:
        errors.append(f"{source}: maximum is 64 appearance options")
    wheels = table_after(table, r"\bwheels\s*=")
    ids: set[tuple[str, str]] = set()
    defaults: set[str] = set()
    for index, row in enumerate(rows, 1):
        label = f"{source}: appearance option {index}"
        category, key = literal_field(row, "category"), literal_field(row, "id")
        for value in (category, key):
            if value is not None and not DETAIL_ID_RE.fullmatch(value):
                errors.append(f"{label}: invalid category or id {value!r}")
        stock = re.search(r"\bstock\s*=\s*true\b", row)
        if category and key:
            if (category, key) in ids or (stock and category in defaults):
                errors.append(f"{label}: duplicate option or stock entry {category}/{key}")
            ids.add((category, key))
            if stock:
                defaults.add(category)
        price = literal_number(row, "price")
        if price is not None and (not price.is_integer() or not 0 <= price <= 1000000 or (stock and price)):
            errors.append(f"{label}: invalid price")
        bottles = literal_number(row, "bottles")
        if bottles is not None and (not bottles.is_integer() or not 0 <= bottles <= 10 or
                                    (bottles and (stock or category not in (None, "nitro")))):
            errors.append(f"{label}: invalid nitro bottles")
        groups = literal_field(row, "groups")
        check_attachment(row, f"appearance option {index}")
        if category == "wheels" and groups and wheels and len(groups.split()) != len(top_level_tables(wheels[0])):
            errors.append(f"{label}: expected one group per replacement wheel")
        check_texture(label, literal_field(row, "material_name"), literal_field(row, "texture"))


def validate_drive_profiles(text: str, path: pathlib.Path) -> list[str]:
    # Only check literal calls. Lua expressions and aliases are resolved at runtime.
    calls = re.compile(r'''\bmc3\.player\.vehicle_profile\s*\(\s*(\d+|\w+(?:\.\w+)*|["']active["'])\s*,\s*\{''')
    number = re.compile(r'\s*(\w+)\s*=\s*(-?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)\s*')
    limits = {'top': (18, 504), 'accel': (.1, 60), 'brake': (.1, 40), 'drag': (0, .02),
              'grip': (.05, 3), 'loss': (.05, 1), 'steering': (5, 65),
              'half_width': (.4, 2), 'half_length': (.75, 5)}
    errors = []
    for call in calls.finditer(text):
        if '--' in text[text.rfind('\n', 0, call.start())+1:call.start()]:
            continue
        end = matching_brace(text, call.end()-1)
        if end is None:
            continue
        parts = re.split('[,;]', text[call.end():end])
        fields = [number.fullmatch(part) for part in parts if part.strip()]
        if not all(fields):
            continue
        h = {m[1]: float(m[2]) for m in fields}
        prefix = f'{path}:{text.count(chr(10), 0, call.start())+1}: vehicle_profile'
        if h.get('vehicle_class') not in (0, 1, 2, 3, 4, 5, 6, 9, 10):
            errors.append(f'{prefix}: invalid or missing vehicle_class')
        length = h.get('half_length', 1.4 if h.get('vehicle_class') in (5, 6, 10) else 2.35)
        ranges = dict(limits, wheelbase=(.75, 2*length), traffic_speed=(0, 0 if call[1]=='0' else h.get('top', 504)))
        for key, (low, high) in ranges.items():
            if key not in h and key not in ('top', 'accel', 'brake', 'drag', 'grip', 'loss'):
                continue
            if not low <= h.get(key, math.nan) <= high:
                errors.append(f'{prefix}: expected {key} in {low}..{high}')
    return errors


def validate_vehicle_scripts(mod_dir: pathlib.Path, scripts: list[pathlib.Path]) -> tuple[list[str], list[str]]:
    errors: list[str] = []
    warnings: list[str] = []
    registered: dict[str, tuple[set[str], set[str], pathlib.Path]] = {}
    dynamic_components: set[str] = set()
    vehicle_ids: set[str] = set()
    calls = re.compile(r"mc3\s*\.\s*car\s*\.\s*register_vehicle\s*\(\s*\{")

    for script_path in scripts:
        text = script_path.read_text(encoding="utf-8", errors="replace")
        errors.extend(validate_drive_profiles(text, script_path.relative_to(mod_dir)))
        for call in calls.finditer(text):
            opening = text.find("{", call.start())
            closing = matching_brace(text, opening)
            if closing is None:
                errors.append(f"{script_path.relative_to(mod_dir)}: unclosed register_vehicle table")
                continue
            table = text[opening + 1:closing]
            vehicle_id = literal_field(table, "id")
            vehicle_class = literal_field(table, "class")
            if vehicle_id:
                if not VEHICLE_ID_RE.fullmatch(vehicle_id):
                    errors.append(f"{script_path.relative_to(mod_dir)}: invalid vehicle id {vehicle_id!r}")
                elif vehicle_id in vehicle_ids:
                    errors.append(f"{script_path.relative_to(mod_dir)}: duplicate vehicle id {vehicle_id!r}")
                vehicle_ids.add(vehicle_id)
            if vehicle_class and vehicle_class not in VEHICLE_CLASSES:
                errors.append(f"{script_path.relative_to(mod_dir)}: unknown vehicle class {vehicle_class!r}")
            if not vehicle_id:
                warnings.append(f"{script_path.relative_to(mod_dir)}: vehicle id is not a literal; attachment checks are limited")

            obj_path: pathlib.Path | None = None
            names: set[str] = set()
            materials: set[str] | None = None
            missing_uvs: set[str] = set()
            obj_name = literal_field(table, "obj")
            if obj_name:
                if not is_safe_rel(obj_name):
                    errors.append(f"{script_path.relative_to(mod_dir)}: unsafe vehicle OBJ path {obj_name!r}")
                else:
                    obj_path = mod_dir / obj_name
                    if not obj_path.is_file():
                        errors.append(f"{script_path.relative_to(mod_dir)}: vehicle OBJ not found: {obj_name}")
                    elif obj_path.suffix.lower() != ".obj":
                        warnings.append(f"{script_path.relative_to(mod_dir)}: vehicle asset is not an OBJ: {obj_name}")
                    else:
                        names, materials, missing_uvs = obj_features(obj_path)

            referenced: set[str] = set()

            def check_attachment(table_text: str, label: str) -> None:
                groups = literal_field(table_text, "groups")
                if not groups or not obj_path:
                    return
                for group in groups.split():
                    if group in referenced:
                        errors.append(f"{script_path.relative_to(mod_dir)}: duplicate attachment group {group!r}")
                    referenced.add(group)
                    if group not in names:
                        errors.append(
                            f"{script_path.relative_to(mod_dir)}: {label} references missing OBJ group/object {group!r}"
                        )

            rider = table_after(table, r"\brider\s*=")
            if rider:
                check_attachment(rider[0], "rider")
                animation = table_after(rider[0], r"\banimation\s*=")
                if animation:
                    for field, maximum in RIDER_ANIMATION_LIMITS.items():
                        value = literal_number(animation[0], field)
                        if value is not None and (not math.isfinite(value) or not 0 <= value <= maximum):
                            errors.append(
                                f"{script_path.relative_to(mod_dir)}: rider animation {field} must be between 0 and {maximum}"
                            )
                if vehicle_class and vehicle_class not in {"Chopper", "SportBike"}:
                    warnings.append(
                        f"{script_path.relative_to(mod_dir)}: rider attachment is intended for Chopper or SportBike vehicles"
                    )

            details = table_after(table, r"\bdetails\s*=")
            detail_ids: set[str] = set()
            if details:
                detail_tables = top_level_tables(details[0])
                if len(detail_tables) > 16:
                    errors.append(f"{script_path.relative_to(mod_dir)}: vehicle has {len(detail_tables)} details; maximum is 16")
                for detail in detail_tables:
                    detail_id = literal_field(detail, "id")
                    state = literal_field(detail, "state") or "always"
                    if not detail_id:
                        errors.append(f"{script_path.relative_to(mod_dir)}: vehicle detail is missing a literal id")
                    elif not DETAIL_ID_RE.fullmatch(detail_id):
                        errors.append(f"{script_path.relative_to(mod_dir)}: invalid vehicle detail id {detail_id!r}")
                    elif detail_id in detail_ids:
                        errors.append(f"{script_path.relative_to(mod_dir)}: duplicate vehicle detail id {detail_id!r}")
                    else:
                        detail_ids.add(detail_id)
                    if state not in DETAIL_STATES:
                        errors.append(f"{script_path.relative_to(mod_dir)}: unknown detail state {state!r}")
                    check_attachment(detail, f"detail {detail_id or '?'}")
                    emission = literal_number(detail, "emission")
                    if emission is not None and (not math.isfinite(emission) or not 0 <= emission <= 4):
                        errors.append(f"{script_path.relative_to(mod_dir)}: detail emission must be between 0 and 4")

                registered[vehicle_id or f"{script_path}:{call.start()}"] = (detail_ids, referenced, script_path)

            wheels = table_after(table, r"\bwheels\s*=")
            if wheels:
                wheel_tables = top_level_tables(wheels[0])
                if len(wheel_tables) > 8:
                    errors.append(f"{script_path.relative_to(mod_dir)}: vehicle has {len(wheel_tables)} wheels; maximum is 8")
                for number, wheel in enumerate(wheel_tables, 1):
                    check_attachment(wheel, f"wheel {number}")
                    radius = literal_number(wheel, "radius")
                    if radius is not None and (not math.isfinite(radius) or not 0.05 <= radius <= 3):
                        errors.append(f"{script_path.relative_to(mod_dir)}: wheel {number} radius must be between 0.05 and 3")

            validate_appearance(table, mod_dir, materials, missing_uvs, check_attachment, errors,
                                str(script_path.relative_to(mod_dir)))

            flames = table_after(table, r"\bnitro_flames\s*=")
            if flames:
                flame_tables = top_level_tables(flames[0])
                if len(flame_tables) > 8:
                    errors.append(
                        f"{script_path.relative_to(mod_dir)}: vehicle has {len(flame_tables)} nitro_flames; maximum is 8"
                    )
                for number, flame in enumerate(flame_tables, 1):
                    for axis in ("x", "y", "z"):
                        value = literal_number(flame, axis)
                        if value is not None and (not math.isfinite(value) or abs(value) > 10):
                            errors.append(
                                f"{script_path.relative_to(mod_dir)}: nitro_flames[{number}].{axis} must be within -10..10"
                            )
                    dvals = [literal_number(flame, axis) for axis in ("dx", "dy", "dz")]
                    if all(v is not None for v in dvals):
                        if any(not math.isfinite(v) for v in dvals):
                            errors.append(
                                f"{script_path.relative_to(mod_dir)}: nitro_flames[{number}] direction must be finite"
                            )
                        elif math.sqrt(sum(v * v for v in dvals)) <= 1e-4:
                            errors.append(
                                f"{script_path.relative_to(mod_dir)}: nitro_flames[{number}] direction cannot be zero"
                            )

            bloom = table_after(table, r"\bbloom\s*=")
            if bloom:
                for field, (lo, hi) in (("power", (0.0, 4.0)), ("threshold", (0.0, 1.0)), ("intensity", (0.0, 4.0))):
                    value = literal_number(bloom[0], field)
                    if value is not None and (not math.isfinite(value) or not lo <= value <= hi):
                        errors.append(
                            f"{script_path.relative_to(mod_dir)}: bloom.{field} must be between {lo} and {hi}"
                        )

    # Collect literal standalone components before checking their detail setters.
    # Dynamic ids/tables are still checked by the runtime.
    for script_path in scripts:
        text = script_path.read_text(encoding="utf-8", errors="replace")
        for call in re.finditer(r"mc3\s*\.\s*car\s*\.\s*set_component\s*\(\s*([^,]+),\s*", text):
            target = re.fullmatch(r"\s*(['\"])(.*?)\1\s*", call[1])
            opening = call.end()
            if text[opening:opening + 1] != "{":
                if target:
                    dynamic_components.add(target[2])
                continue
            closing = matching_brace(text, opening)
            prefix = f"{script_path.relative_to(mod_dir)}: component"
            if closing is None:
                errors.append(f"{prefix}: unclosed table")
                continue
            component = text[opening + 1:closing]
            component_id = literal_field(component, "id")
            if target and component_id is None:
                dynamic_components.add(target[2])
            if component_id is not None and not DETAIL_ID_RE.fullmatch(component_id):
                errors.append(f"{prefix}: invalid id {component_id!r}")
            obj = literal_field(component, "obj")
            if obj is not None and (not is_safe_rel(obj) or pathlib.Path(obj).suffix.lower() != ".obj" or not (mod_dir / obj).is_file()):
                errors.append(f"{prefix}: OBJ not found or invalid path: {obj!r}")
            state = literal_field(component, "state")
            if state is not None and state not in DETAIL_STATES:
                errors.append(f"{prefix}: unknown state {state!r}")
            for field, low, high in (("x", -10, 10), ("y", -10, 10), ("z", -10, 10),
                                     ("emission", 0, 4), ("scale", 0, 100), ("units", 0, 10000)):
                value = literal_number(component, field)
                if value is not None and (not math.isfinite(value) or not low <= value <= high or
                                           (field in {"scale", "units"} and value == 0)):
                    errors.append(f"{prefix}: {field} outside {low}..{high}")
            if target and component_id and target[2] in registered:
                registered[target[2]][0].add(component_id)

    for script_path in scripts:
        text = script_path.read_text(encoding="utf-8", errors="replace")
        for match in re.finditer(
            r"mc3\s*\.\s*car\s*\.(set_detail|set_detail_position|set_exhaust_position)\s*\(\s*"
            r"([\"'])(.*?)\2\s*(?:,\s*([\"'])(.*?)\4)?",
            text,
        ):
            vehicle_id = match.group(3)
            detail_id = "exhaust" if match.group(1) == "set_exhaust_position" else match.group(5)
            if not detail_id:
                continue
            candidates = [data for key, data in registered.items() if key == vehicle_id]
            if not candidates:
                continue
            detail_ids = candidates[0][0]
            if detail_id not in detail_ids and vehicle_id not in dynamic_components:
                errors.append(f"{script_path.relative_to(mod_dir)}: {match.group(1)} references unknown detail {detail_id!r}")

    return errors, warnings


def validate_actor(path: pathlib.Path) -> str | None:
    with path.open("rb") as stream:
        header = stream.read(20)
        if len(header) < 20:
            return "truncated actor header"
        magic, n, count, frames, side = struct.unpack("<4s4I", header)
        if magic not in (b"M3A1", b"M3A2"):
            return "expected M3A1 or M3A2"
        if not (0 < n <= 65535 and 0 < count <= 196608 and count % 3 == 0
                and 0 < frames <= 1024 and 0 < side <= 1024 and side & (side - 1) == 0):
            return "invalid vertex, index, frame or texture dimensions"
        stride = 12 if magic == b"M3A2" else 8
        size = 20 + 2 * count + n * (stride + 6 * frames) + 4 * side * side
        if size != path.stat().st_size or size > 112 << 20:
            return "invalid actor byte length"
        if any(i >= n for i, in struct.iter_unpack("<H", stream.read(2 * count))):
            return "actor index outside vertex array"
        if any(not abs(x) <= 1024 for x, in struct.iter_unpack("<f", stream.read(8 * n))):
            return "invalid actor texture coordinates"
    return None


def validate_mod_dir(mod_dir: pathlib.Path) -> tuple[list[str], list[str], dict]:
    errors: list[str] = []
    warnings: list[str] = []
    manifest_data: dict = {}

    if not mod_dir.is_dir():
        return [f"Mod directory does not exist: {mod_dir}"], warnings, manifest_data

    manifest_path = mod_dir / "metadata.json"
    if not manifest_path.is_file():
        return [f"Missing required manifest: {manifest_path}"], warnings, manifest_data

    if manifest_path.stat().st_size == 0 or manifest_path.stat().st_size > MAX_MANIFEST_BYTES:
        errors.append(f"metadata.json size must be between 1 and {MAX_MANIFEST_BYTES} bytes")
    else:
        try:
            loaded = json.loads(manifest_path.read_text(encoding="utf-8"))
            if not isinstance(loaded, dict):
                errors.append("metadata.json root must be a JSON object")
            else:
                manifest_data = loaded
        except Exception as exc:
            errors.append(f"Invalid JSON in metadata.json: {exc}")

    for key in REQUIRED_KEYS:
        val = manifest_data.get(key)
        if not isinstance(val, str) or not val.strip():
            errors.append(f"Missing or empty string field in metadata.json: {key!r}")

    if "mod_id" in manifest_data:
        mod_id = manifest_data["mod_id"]
        if not isinstance(mod_id, str) or not MOD_ID_RE.fullmatch(mod_id):
            errors.append("metadata.json 'mod_id' must be 1–64 lowercase ASCII letters, digits, dots, underscores, or hyphens, starting with a letter or digit")
    else:
        warnings.append("metadata.json has no 'mod_id'; mcdk init generates a UUIDv4 for new projects")

    for cat_key in ("category", "sub_category"):
        if cat_key in manifest_data:
            cat_val = manifest_data[cat_key]
            if not isinstance(cat_val, str) or not CATEGORY_RE.fullmatch(cat_val):
                errors.append(
                    f"metadata.json {cat_key!r} must be 1–32 lowercase ASCII letters, digits, underscores, or hyphens, starting with a letter or digit"
                )

    if "load_order" in manifest_data and not isinstance(manifest_data["load_order"], (int, float)):
        errors.append("metadata.json 'load_order' must be a number")

    for ver_key in ("sdk_ver", "app_ver"):
        if ver_key in manifest_data:
            ver_val = manifest_data[ver_key]
            if not isinstance(ver_val, str) or not re.fullmatch(r"v?\d+\.\d+(?:\.\d+)?", ver_val.strip(), re.IGNORECASE):
                errors.append(f"metadata.json {ver_key!r} must be a version string such as '1.7' or '2.0.1'")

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

    scripts: list[pathlib.Path] = []
    for p in mod_dir.rglob("*"):
        rel = p.relative_to(mod_dir).as_posix()
        if not is_safe_rel(rel):
            errors.append(f"Unsafe path in mod folder: {rel}")
        elif p.is_file() and p.suffix.lower() == ".lua":
            scripts.append(p)
        elif p.is_file() and p.suffix == ".m3a":
            problem = validate_actor(p)
            if problem:
                errors.append(f"{rel}: {problem}")
        elif p.is_file() and p.suffix == ".pcm":
            size = p.stat().st_size
            if not 0 < size <= 960000 or size % 2:
                errors.append(f"{rel}: expected 1..480000 signed 16-bit samples")
        elif p.is_file() and p.suffix == ".rgba" and p.stat().st_size != 65536:
            errors.append(f"{rel}: expected a 128x128 RGBA8 control icon")
        elif p.is_file() and p.suffix == ".bgra" and p.stat().st_size not in {4 << (2 * n) for n in range(11)}:
            errors.append(f"{rel}: expected a square power-of-two BGRA8 texture, 1..1024 pixels per side")
        elif p.is_file() and p.suffix.lower() == ".mesh":
            head = p.read_bytes()[:32].decode("ascii", errors="ignore")
            if not head.startswith("version:"):
                errors.append(f"Invalid MC3 .mesh header in {rel} (expected 'version: 1.10' or '2.00')")
        elif p.is_file() and p.suffix.lower() == ".obj" and not p.with_suffix(".mesh").is_file():
            warnings.append(f"{rel} uses raw OBJ; SDK 0.1.8 supports direct vehicle registration")

    vehicle_errors, vehicle_warnings = validate_vehicle_scripts(mod_dir, scripts)
    errors.extend(vehicle_errors)
    warnings.extend(vehicle_warnings)
    return errors, warnings, manifest_data


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate an MC3DR mod folder")
    parser.add_argument("mod_dir", help="Path to the mod directory containing metadata.json")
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
