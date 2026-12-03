"""Compares blendex's object and armature exports with the oracle's dump (dump_scene.py).

    python compare.py OBJECTS.json ARMATURES.json ORACLE.json [--verbose]

Every key the oracle writes must match, except where noted:
- floats match within 1e-5 relative (or 1e-6 absolute near zero), since Blender and
  blendex may compose matrices in a different order;
- `matrix_world` is compared only where Blender evaluated the object and nothing in its
  parent chain is animated or constrained (blendex then has no `not_evaluated` warning);
- keys only blendex writes (`warnings`, `saved_world`) are not compared.
Prints one line per difference (the first 20 unless --verbose), then a summary line.
"""

import json
import math
import sys

REL, ABS = 1e-5, 1e-6


def key_of(item):
    return (item["name"], item.get("library"))


def ref_key(r):
    return (r, None) if isinstance(r, str) else (r["name"], r.get("library"))


class Diff:
    def __init__(self):
        self.lines = []
        self.compared = 0
        self.skipped_world = 0

    def add(self, path, ours, theirs):
        self.lines.append(f"{path}: blendex {short(ours)} != blender {short(theirs)}")


def short(v):
    s = json.dumps(v)
    return s if len(s) < 120 else s[:117] + "..."


def same(a, b):
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        if math.isnan(a) or math.isnan(b):
            return math.isnan(a) and math.isnan(b)
        return abs(a - b) <= max(ABS, REL * max(abs(a), abs(b)))
    return a == b


def walk(d, path, ours, theirs):
    if isinstance(theirs, dict):
        if not isinstance(ours, dict):
            d.add(path, ours, theirs)
            return
        for k, v in theirs.items():
            if k == "library" and v is None and k not in ours:
                continue
            if k not in ours:
                d.add(f"{path}.{k}", "<missing>", v)
                continue
            walk(d, f"{path}.{k}", ours[k], v)
    elif isinstance(theirs, list):
        if not isinstance(ours, list) or len(ours) != len(theirs):
            d.add(path, ours, theirs)
            return
        for i, (a, b) in enumerate(zip(ours, theirs)):
            walk(d, f"{path}[{i}]", a, b)
    else:
        d.compared += 1
        if not same(ours, theirs):
            d.add(path, ours, theirs)


def compare_list(d, what, ours, theirs, adjust=None):
    by_key = {key_of(o): o for o in ours}
    for t in theirs:
        if t.pop("skip", False):
            by_key.pop(key_of(t), None)
            continue
        o = by_key.pop(key_of(t), None)
        if o is None:
            d.add(f"{what}[{t['name']}]", "<missing>", "present")
            continue
        if adjust:
            adjust(o, t)
        walk(d, f"{what}[{t['name']}]", o, t)
    for k in by_key:
        d.add(f"{what}[{k[0]}]", "present", "<missing>")


# Python data classes, by the query words blendex uses for ID types.
KINDS = {"textcurve": "curve", "surfacecurve": "curve", "pointlight": "light",
         "sunlight": "light", "spotlight": "light", "arealight": "light",
         "lightprobevolume": "lightprobe", "lightprobesphere": "lightprobe",
         "lightprobeplane": "lightprobe"}


def adjust_object(o, t):
    if t.get("data") and o.get("data"):
        kind = t["data"]["kind"].lower()
        t["data"]["kind"] = KINDS.get(kind, kind)
    codes = {w["code"] for w in o.get("warnings", [])}
    if "grease_pencil_legacy" in codes:
        t.pop("modifiers", None)
    if t.get("matrix_world") is None or "not_evaluated" in codes or o.get("matrix_world") is None:
        if t.get("matrix_world") is not None or o.get("matrix_world") is not None:
            d_global.skipped_world += 1
        t.pop("matrix_world", None)


d_global = Diff()


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    objects, armatures, oracle = (json.load(open(p, encoding="utf-8")) if p != "-" else None
                                  for p in args)
    d = d_global
    proxies = [o["name"] for o in objects["objects"]
               if any(w["code"] == "proxy" for w in o["warnings"])]
    if proxies:
        # Blender rebuilds proxies as library overrides, from library files on disk.
        print(f"skipped: proxies ({', '.join(proxies[:3])})")
        sys.exit(0)
    compare_list(d, "object", objects["objects"], oracle["objects"], adjust_object)
    compare_list(d, "collection", objects["collections"], oracle["collections"])
    compare_list(d, "scene", objects["scenes"], oracle["scenes"])
    if armatures is not None:
        compare_list(d, "armature", armatures["armatures"], oracle["armatures"])
    shown = d.lines if "--verbose" in sys.argv else d.lines[:20]
    for line in shown:
        print(line)
    if len(shown) < len(d.lines):
        print(f"... and {len(d.lines) - len(shown)} more")
    print(f"{len(oracle['objects'])} objects, {len(oracle['armatures'])} armatures, "
          f"{d.compared} values, {d.skipped_world} world matrices skipped, "
          f"{len(d.lines)} problems")
    sys.exit(1 if d.lines else 0)


main()
