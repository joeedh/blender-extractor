"""Compares `blendex export mesh` output with dump_mesh.py's oracle output.

    python tests/oracle/compare.py OURS.json ORACLE.json [--verbose]

Counts and topology must match exactly. Attributes are matched by (name, domain, type);
float data is compared as float32 bit patterns. Attributes renamed with `__DUPLICATE_`
are listed but not compared (Blender drops them). Exit status 1 on any mismatch.
"""

import json
import math
import struct
import sys


def f32(v):
    if v is None:
        return None
    return struct.unpack("<I", struct.pack("<f", float(v)))[0]


def is_nan_bits(b):
    return (b & 0x7F800000) == 0x7F800000 and (b & 0x007FFFFF) != 0


def flatten(data):
    if isinstance(data, dict) and "f32bits" in data:
        return data["f32bits"]
    out = []
    for e in data:
        if isinstance(e, list):
            out.extend(e)
        else:
            out.append(e)
    return out


def unwrap(env):
    """The full data of a bulk envelope (export must run without --max-items)."""
    if isinstance(env, dict) and "$t" in env:
        if "elided" in env:
            raise SystemExit("export output is elided; run export without --max-items")
        return env["data"]
    return env


FLOAT_TYPES = {"float", "float2", "float3", "float4", "color_float", "quaternion", "float4x4"}


def same_values(model_type, ours, theirs):
    a, b = flatten(ours), flatten(theirs)
    if len(a) != len(b):
        return f"length {len(a)} vs {len(b)}"
    floaty = model_type in FLOAT_TYPES
    bits = isinstance(theirs, dict) and "f32bits" in theirs
    bad = 0
    first = None
    for i, (x, y) in enumerate(zip(a, b)):
        if bits:
            # JSON cannot carry a NaN's payload, so any NaN matches any NaN.
            same = f32(x) == y or (is_nan_bits(y) and math.isnan(float(x)))
        else:
            same = f32(x) == f32(y) if floaty else int(x) == int(y)
        if not same:
            bad += 1
            if first is None:
                first = (i, x, y)
    if bad:
        return f"{bad} values differ, first at {first[0]}: {first[1]} vs {first[2]}"
    return None


# Corner normals are computed, not stored, so float32 rounding (and the order of sums)
# can differ in the last bits. This is the largest per-component difference allowed.
NORMAL_TOLERANCE = 1e-5


def compare_normals(ours, theirs):
    a, b = flatten(ours), flatten(theirs)
    if len(a) != len(b):
        return f"length {len(a)} vs {len(b)}", 0.0
    worst, at, bad = 0.0, 0, 0
    for i, (x, y) in enumerate(zip(a, b)):
        y = struct.unpack("<f", struct.pack("<I", y))[0] if isinstance(theirs, dict) else y
        d = abs(float(x) - float(y))
        if d > worst:
            worst, at = d, i
        bad += d > NORMAL_TOLERANCE
    if bad:
        return f"{bad} components differ by more than {NORMAL_TOLERANCE}, worst {worst:.3g} at {at}", worst
    return None, worst


def compare_mesh(ours, theirs, problems, notes):
    name = ours["name"]

    def bad(msg):
        problems.append(f"{name}: {msg}")

    if ours["counts"] != theirs["counts"]:
        bad(f"counts {ours['counts']} vs {theirs['counts']}")
        return
    topo = ours["topology"]
    if topo is None:
        bad("no topology")
    else:
        for k in ("edge_verts", "face_offsets", "corner_verts", "corner_edges"):
            diff = same_values("int32", unwrap(topo[k]), theirs["topology"][k])
            if diff:
                bad(f"topology.{k}: {diff}")

    topo_names = {".edge_verts", ".corner_vert", ".corner_edge"}
    mine = {}
    for a in ours["attributes"]:
        if "duplicate_of" in a:
            notes.append(f"{name}: '{a['name']}' renamed from '{a['duplicate_of']}' (not compared)")
            continue
        mine[(a["name"], a["domain"], a["type"])] = unwrap(a["data"])
    oracle = {}
    for a in theirs["attributes"]:
        if a["name"] in topo_names:
            continue
        if a["data"] is None:
            notes.append(f"{name}: oracle cannot read '{a['name']}' ({a['type']})")
            continue
        oracle[(a["name"], a["domain"], a["type"])] = a["data"]
    for key in sorted(set(oracle) - set(mine)):
        bad(f"missing attribute {key}")
    for key in sorted(set(mine) - set(oracle)):
        bad(f"extra attribute {key}")
    for key in sorted(set(mine) & set(oracle)):
        diff = same_values(key[2], mine[key], oracle[key])
        if diff:
            bad(f"attribute {key}: {diff}")

    if ours.get("corner_normals") is not None:
        if theirs.get("corner_normals") is None:
            bad("corner_normals written, but Blender has none")
        else:
            diff, worst = compare_normals(unwrap(ours["corner_normals"]), theirs["corner_normals"])
            if diff:
                bad(f"corner_normals: {diff}")
            elif worst > 0:
                notes.append(f"{name}: corner_normals within {worst:.3g}")

    for k in ("uv_maps", "color_attributes"):
        if ours[k] != theirs[k]:
            bad(f"{k} {ours[k]} vs {theirs[k]}")
    og, tg = ours["vertex_groups"], theirs["vertex_groups"]
    if og["names"] != tg["names"]:
        bad(f"vertex group names {og['names'][:6]}... vs {tg['names'][:6]}...")
    if og["active"] != tg["active"]:
        bad(f"active vertex group {og['active']} vs {tg['active']}")
    ow, tw = og["weights"], tg["weights"]
    if (ow is None) != (tw is None):
        bad(f"weights present: {ow is not None} vs {tw is not None}")
    elif ow is not None:
        for k, t in (("offsets", "int32"), ("group", "int32"), ("weight", "float")):
            diff = same_values(t, unwrap(ow[k]), tw[k])
            if diff:
                bad(f"weights.{k}: {diff}")

    ok, tk = ours["shape_keys"], theirs["shape_keys"]
    if (ok is None) != (tk is None):
        bad(f"shape keys present: {ok is not None} vs {tk is not None}")
    elif ok is not None and ok["relative"] != tk["relative"]:
        bad(f"shape keys relative: {ok['relative']} vs {tk['relative']}")
    elif ok is not None and f32(ok["eval_time"]) != f32(tk["eval_time"]):
        bad(f"shape keys eval_time: {ok['eval_time']} vs {tk['eval_time']}")
    elif ok is not None and len(ok["keys"]) != len(tk["keys"]):
        bad(f"{len(ok['keys'])} shape keys vs {len(tk['keys'])}")
    elif ok is not None:
        for a, b in zip(ok["keys"], tk["keys"]):
            for k in ("name", "relative_to", "vertex_group", "mute", "interpolation"):
                if a[k] != b[k]:
                    bad(f"shape key {a['name']}.{k}: {a[k]} vs {b[k]}")
            for k in ("value", "slider_min", "slider_max", "frame"):
                if f32(a[k]) != f32(b[k]):
                    bad(f"shape key {a['name']}.{k}: {a[k]} vs {b[k]}")
            diff = same_values("float3", unwrap(a["positions"]), b["positions"])
            if diff:
                bad(f"shape key {a['name']} positions: {diff}")
    if ours["materials"] != theirs["materials"]:
        bad(f"materials {ours['materials']} vs {theirs['materials']}")
    for u in ours["unsupported"]:
        notes.append(f"{name}: unsupported {u}")
    for w in ours["warnings"]:
        notes.append(f"{name}: warning {w['code']}: {w['message']}")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    verbose = "--verbose" in sys.argv
    ours = json.load(open(args[0], encoding="utf-8"))
    theirs = json.load(open(args[1], encoding="utf-8"))
    by_name = {m["name"]: m for m in theirs["meshes"]}
    problems, notes = [], []
    for m in ours["meshes"]:
        if m["name"] not in by_name:
            problems.append(f"{m['name']}: not in the oracle")
            continue
        compare_mesh(m, by_name.pop(m["name"]), problems, notes)
    for name in by_name:
        problems.append(f"{name}: in the oracle but not exported")
    for p in problems:
        print("FAIL", p)
    if verbose:
        for n in notes:
            print("note", n)
    print(f"{len(ours['meshes'])} meshes, {len(problems)} problems")
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
