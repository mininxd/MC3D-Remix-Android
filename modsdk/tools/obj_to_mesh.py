#!/usr/bin/env python3
"""Convert Wavefront .obj (+ .mtl) into MC3 native ASCII .mesh (version: 1.10)."""

from __future__ import annotations

import argparse
import math
import pathlib
import sys
from typing import Dict, List, Optional, Tuple


Vec3 = Tuple[float, float, float]
Vec2 = Tuple[float, float]


def _normalize(v: Vec3) -> Vec3:
    x, y, z = v
    ln = math.sqrt(x * x + y * y + z * z)
    if ln <= 1e-8:
        return (0.0, 1.0, 0.0)
    inv = 1.0 / ln
    return (x * inv, y * inv, z * inv)


def _sub(a: Vec3, b: Vec3) -> Vec3:
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def _cross(a: Vec3, b: Vec3) -> Vec3:
    return (
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0],
    )


def parse_mtl(mtl_path: pathlib.Path) -> Dict[str, dict]:
    materials: Dict[str, dict] = {}
    if not mtl_path.is_file():
        return materials
    cur_name: Optional[str] = None
    for raw in mtl_path.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        cmd = parts[0]
        if cmd == "newmtl" and len(parts) >= 2:
            cur_name = " ".join(parts[1:])
            materials.setdefault(
                cur_name,
                {
                    "ka": (0.20, 0.20, 0.20),
                    "kd": (0.85, 0.85, 0.85),
                    "ks": (0.50, 0.50, 0.50),
                    "ns": 64.0,
                },
            )
        elif cur_name is not None:
            mat = materials[cur_name]
            if cmd in {"Ka", "Kd", "Ks"} and len(parts) >= 4:
                val = (float(parts[1]), float(parts[2]), float(parts[3]))
                mat[cmd.lower()] = val
            elif cmd == "Ns" and len(parts) >= 2:
                mat["ns"] = max(1.0, min(1000.0, float(parts[1])))
    return materials


def _resolve_obj_index(raw_idx: int, count: int) -> int:
    if raw_idx > 0:
        return raw_idx - 1
    if raw_idx < 0:
        return count + raw_idx
    return -1


def parse_obj(obj_path: pathlib.Path) -> dict:
    positions: List[Vec3] = []
    texcoords: List[Vec2] = []
    normals: List[Vec3] = []
    materials: Dict[str, dict] = {}
    mat_order: List[str] = []
    mat_tris: Dict[str, List[Tuple[Tuple[int, int, int], Tuple[int, int, int], Tuple[int, int, int]]]] = {}

    cur_mtl = "default"
    base_dir = obj_path.parent

    def ensure_mat(name: str) -> str:
        if name not in mat_tris:
            mat_order.append(name)
            mat_tris[name] = []
        return name

    for raw in obj_path.read_text(encoding="utf-8", errors="ignore").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        cmd = parts[0]
        if cmd == "v" and len(parts) >= 4:
            positions.append((float(parts[1]), float(parts[2]), float(parts[3])))
        elif cmd == "vt" and len(parts) >= 3:
            texcoords.append((float(parts[1]), 1.0 - float(parts[2])))
        elif cmd == "vn" and len(parts) >= 4:
            normals.append(_normalize((float(parts[1]), float(parts[2]), float(parts[3]))))
        elif cmd == "mtllib" and len(parts) >= 2:
            mtl_rel = " ".join(parts[1:])
            materials.update(parse_mtl(base_dir / mtl_rel))
        elif cmd == "usemtl" and len(parts) >= 2:
            cur_mtl = " ".join(parts[1:])
        elif cmd == "f" and len(parts) >= 4:
            ensure_mat(cur_mtl)
            verts: List[Tuple[int, int, int]] = []
            for tok in parts[1:]:
                segs = tok.split("/")
                vi = _resolve_obj_index(int(segs[0]), len(positions))
                ti = _resolve_obj_index(int(segs[1]), len(texcoords)) if len(segs) > 1 and segs[1] else -1
                ni = _resolve_obj_index(int(segs[2]), len(normals)) if len(segs) > 2 and segs[2] else -1
                if 0 <= vi < len(positions):
                    verts.append((vi, ti, ni))
            if len(verts) < 3:
                continue
            for k in range(1, len(verts) - 1):
                mat_tris[cur_mtl].append((verts[0], verts[k], verts[k + 1]))

    return {
        "positions": positions,
        "texcoords": texcoords,
        "normals": normals,
        "materials": materials,
        "mat_order": [m for m in mat_order if mat_tris.get(m)],
        "mat_tris": mat_tris,
    }


def convert_obj_to_mesh(
    obj_path: pathlib.Path,
    mesh_path: Optional[pathlib.Path] = None,
    scale: float = 1.0,
    center: bool = False,
) -> dict:
    parsed = parse_obj(obj_path)
    positions: List[Vec3] = parsed["positions"]
    if not positions or not parsed["mat_order"]:
        raise ValueError(f"OBJ contains no renderable geometry: {obj_path}")

    if center:
        xs = [p[0] for p in positions]
        ys = [p[1] for p in positions]
        zs = [p[2] for p in positions]
        cx = 0.5 * (min(xs) + max(xs))
        cy = 0.5 * (min(ys) + max(ys))
        cz = 0.5 * (min(zs) + max(zs))
    else:
        cx = cy = cz = 0.0

    scaled_positions: List[Vec3] = [
        ((p[0] - cx) * scale, (p[1] - cy) * scale, (p[2] - cz) * scale) for p in positions
    ]

    pool_verts: List[Vec3] = []
    vert_map: Dict[Tuple[float, float, float], int] = {}

    def intern_pos(v: Vec3) -> int:
        key = (round(v[0], 6), round(v[1], 6), round(v[2], 6))
        idx = vert_map.get(key)
        if idx is None:
            idx = len(pool_verts)
            vert_map[key] = idx
            pool_verts.append(v)
        return idx

    pool_norms: List[Vec3] = []
    norm_map: Dict[Tuple[float, float, float], int] = {}

    def intern_norm(n: Vec3) -> int:
        nn = _normalize(n)
        key = (round(nn[0], 5), round(nn[1], 5), round(nn[2], 5))
        idx = norm_map.get(key)
        if idx is None:
            idx = len(pool_norms)
            norm_map[key] = idx
            pool_norms.append(nn)
        return idx

    pool_uvs: List[Vec2] = [(0.0, 0.0)]
    uv_map: Dict[Tuple[float, float], int] = {(0.0, 0.0): 0}

    def intern_uv(uv: Vec2) -> int:
        key = (round(uv[0], 6), round(uv[1], 6))
        idx = uv_map.get(key)
        if idx is None:
            idx = len(pool_uvs)
            uv_map[key] = idx
            pool_uvs.append(uv)
        return idx

    # Build deduplicated material packets (chunk at 30,000 adjuncts so 16-bit IBs never overflow)
    max_packet_adj = 30000
    material_blocks: List[dict] = []
    total_adjs = 0
    total_tris = 0
    total_packets = 0

    src_norms: List[Vec3] = parsed["normals"]
    src_uvs: List[Vec2] = parsed["texcoords"]

    for mtl_name in parsed["mat_order"]:
        tris = parsed["mat_tris"][mtl_name]
        mtl_props = parsed["materials"].get(
            mtl_name,
            {"ka": (0.20, 0.20, 0.20), "kd": (0.85, 0.85, 0.85), "ks": (0.50, 0.50, 0.50)},
        )
        packets: List[Tuple[List[Tuple[int, int, int]], List[Tuple[int, int, int]]]] = []
        cur_adjs: List[Tuple[int, int, int]] = []
        cur_adj_map: Dict[Tuple[int, int, int], int] = {}
        cur_tris: List[Tuple[int, int, int]] = []

        for v0, v1, v2 in tris:
            p0 = scaled_positions[v0[0]]
            p1 = scaled_positions[v1[0]]
            p2 = scaled_positions[v2[0]]
            face_n = _normalize(_cross(_sub(p1, p0), _sub(p2, p0)))

            if len(cur_adjs) + 3 > max_packet_adj and cur_tris:
                packets.append((cur_adjs, cur_tris))
                total_adjs += len(cur_adjs)
                cur_adjs = []
                cur_adj_map = {}
                cur_tris = []

            tri_idx: List[int] = []
            for vi, ti, ni in (v0, v1, v2):
                pv = intern_pos(scaled_positions[vi])
                n_vec = src_norms[ni] if 0 <= ni < len(src_norms) else face_n
                pn = intern_norm(n_vec)
                pt = intern_uv(src_uvs[ti]) if 0 <= ti < len(src_uvs) else 0
                akey = (pv, pn, pt)
                ai = cur_adj_map.get(akey)
                if ai is None:
                    ai = len(cur_adjs)
                    cur_adj_map[akey] = ai
                    cur_adjs.append(akey)
                tri_idx.append(ai)
            cur_tris.append((tri_idx[0], tri_idx[1], tri_idx[2]))
            total_tris += 1

        if cur_tris:
            packets.append((cur_adjs, cur_tris))
            total_adjs += len(cur_adjs)
        total_packets += len(packets)
        material_blocks.append(
            {
                "name": mtl_name,
                "ka": mtl_props["ka"],
                "kd": mtl_props["kd"],
                "ks": mtl_props["ks"],
                "packets": packets,
                "primitives": sum(len(pk[1]) for pk in packets),
            }
        )

    out_path = mesh_path if mesh_path is not None else obj_path.with_suffix(".mesh")
    out_path.parent.mkdir(parents=True, exist_ok=True)

    lines: List[str] = [
        "version: 1.10",
        f"verts: {len(pool_verts)}",
        f"normals: {len(pool_norms)}",
        "colors: 0",
        f"tex1s: {len(pool_uvs)}",
        "tex2s: 0",
        "tangents: 0",
        f"materials: {len(material_blocks)}",
        f"adjuncts: {total_adjs}",
        f"primitives: {total_tris}",
        "matrices: 0",
        "reskins: 0",
    ]
    for x, y, z in pool_verts:
        lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")

    for nx, ny, nz in pool_norms:
        lines.append(f"n {nx:.6f} {ny:.6f} {nz:.6f}")

    for u, v in pool_uvs:
        lines.append(f"t1 {u:.6f} {v:.6f}")

    for idx, mb in enumerate(material_blocks):
        ar, ag, ab = mb["ka"]
        dr, dg, db = mb["kd"]
        sr, sg, sb = mb["ks"]
        lines.append(f"mtl #{idx} {{")
        lines.append(f"\tpackets: {len(mb['packets'])}")
        lines.append(f"\tprimitives: {mb['primitives']}")
        lines.append("\ttextures: 0")
        lines.append("\tillum: ambient")
        lines.append(f"\tambient: {ar:.6f} {ag:.6f} {ab:.6f}")
        lines.append(f"\tdiffuse: {dr:.6f} {dg:.6f} {db:.6f}")
        lines.append(f"\tspecular: {sr:.6f} {sg:.6f} {sb:.6f}")
        lines.append("\tattributes: 0")
        lines.append("}")

    for mb in material_blocks:
        for adjs, tris in mb["packets"]:
            lines.append(f"packet {len(adjs)} {len(tris)} 0 {{")
            for pv, pn, pt in adjs:
                lines.append(f"\tadj {pv} {pn} {pt} 0 0 0")
            for a0, a1, a2 in tris:
                lines.append(f"\ttri {a0} {a1} {a2}")
            lines.append("\tmtx")
            lines.append("}")

    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return {
        "input": str(obj_path),
        "output": str(out_path),
        "verts": len(pool_verts),
        "normals": len(pool_norms),
        "tex1s": len(pool_uvs),
        "materials": len(material_blocks),
        "packets": total_packets,
        "triangles": total_tris,
    }


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Convert Wavefront .obj (+ .mtl) into native MC3 ASCII .mesh (version: 1.10)."
    )
    parser.add_argument("input", help="Input .obj file path")
    parser.add_argument("-o", "--output", default="", help="Output .mesh path (defaults to <input>.mesh)")
    parser.add_argument("--scale", type=float, default=1.0, help="Uniform coordinate scale factor")
    parser.add_argument("--center", action="store_true", help="Center vertices around bounding-box origin")
    args = parser.parse_args(argv)

    in_path = pathlib.Path(args.input).resolve()
    if not in_path.is_file():
        print(f"ERROR: input OBJ not found: {in_path}", file=sys.stderr)
        return 1
    out_path = pathlib.Path(args.output).resolve() if args.output else None
    try:
        info = convert_obj_to_mesh(in_path, out_path, scale=args.scale, center=args.center)
    except Exception as exc:
        print(f"ERROR: conversion failed: {exc}", file=sys.stderr)
        return 1

    print(
        f"Converted {info['input']} -> {info['output']} "
        f"(verts={info['verts']}, normals={info['normals']}, materials={info['materials']}, "
        f"packets={info['packets']}, triangles={info['triangles']})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
