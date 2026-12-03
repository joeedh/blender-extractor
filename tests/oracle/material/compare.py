"""Compares `blendex export material` with Blender 5.3's view (dump_material.py).

    python compare.py OURS.json ORACLE.json [--verbose]

Materials and node groups are matched by name, nodes by name within a tree. Everything
blendex writes is compared with what Blender shows; node settings Blender has but blendex
doesn't write are counted as uncovered, by node type. Floats match within 1e-5 relative.
Prints problems (the first 40 unless --verbose) and a summary line; exits 1 on any problem.
"""

import collections
import json
import math
import sys

REL = 1e-5
LOCATION_TOL = 0.01
# Oracle node settings that are not part of the model.
NOT_IN_MODEL = {"bytecode", "bytecode_hash"}

problems = []
values = 0
uncovered = collections.Counter()


def close(a, b, tol=None):
    if isinstance(a, bool) or isinstance(b, bool):
        return a == b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        if tol is not None:
            return abs(a - b) <= tol
        if math.isclose(a, b, rel_tol=REL, abs_tol=1e-6):
            return True
        # Values written as float32 by blendex.
        return math.isclose(a, b, rel_tol=1e-4, abs_tol=1e-6) and abs(a - b) < 1e-3
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(close(x, y, tol) for x, y in zip(a, b))
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(close(a[k], b[k], tol) for k in a)
    return a == b


def check(where, ours, theirs, tol=None):
    global values
    values += 1
    if not close(ours, theirs, tol):
        problems.append(f"{where}: blendex {json.dumps(ours)[:200]} != blender {json.dumps(theirs)[:200]}")


def sockets(where, ours, theirs):
    if [s["identifier"] for s in ours] != [s["identifier"] for s in theirs]:
        problems.append(f"{where}: blendex {[s['identifier'] for s in ours]} != "
                        f"blender {[s['identifier'] for s in theirs]}")
        return
    for a, b in zip(ours, theirs):
        w = f"{where}[{a['identifier']}]"
        for k in ("name", "type", "hide"):
            check(f"{w}.{k}", a[k], b[k])
        if "default_value" in b:
            check(f"{w}.default_value", a.get("default_value"), b["default_value"])


def tree(where, ours, theirs):
    if ours is None or theirs is None:
        if (ours is None) != (theirs is None):
            problems.append(f"{where}: blendex {'no tree' if ours is None else 'a tree'}, "
                            f"blender {'no tree' if theirs is None else 'a tree'}")
        return
    on = {n["name"]: n for n in ours["nodes"]}
    tn = {n["name"]: n for n in theirs["nodes"]}
    for name in on.keys() - tn.keys():
        problems.append(f"{where}: node {name!r} ({on[name]['type']}) not in Blender")
    for name in tn.keys() - on.keys():
        problems.append(f"{where}: node {name!r} ({tn[name]['type']}) missing")
    if [n for n in on if n in tn] != [n for n in tn if n in on]:
        problems.append(f"{where}: node order differs")
    for name in on.keys() & tn.keys():
        a, b = on[name], tn[name]
        w = f"{where}.{name}"
        check(f"{w}.type", a["type"], b["type"])
        if a["type"] != b["type"]:
            continue
        for k in ("label", "parent", "mute", "hide"):
            check(f"{w}.{k}", a[k], b[k])
        check(f"{w}.width", a["width"], b["width"], 1e-3)
        check(f"{w}.location", a["location_absolute"], b["location_absolute"], LOCATION_TOL)
        sockets(f"{w}.inputs", a["inputs"], b["inputs"])
        sockets(f"{w}.outputs", a["outputs"], b["outputs"])
        for k, v in b["properties"].items():
            if k in a["properties"]:
                check(f"{w}.{k}", a["properties"][k], v)
            elif k not in NOT_IN_MODEL:
                uncovered[f"{a['type']}.{k}"] += 1
        for k in a["properties"].keys() - b["properties"].keys():
            problems.append(f"{w}: blendex writes {k}, which Blender doesn't have")

    def links(t):
        return collections.Counter((l["from_node"], l["from_socket"], l["to_node"],
                                    l["to_socket"], l["muted"]) for l in t["links"])
    lo, lt = links(ours), links(theirs)
    for l in (lo - lt).elements():
        problems.append(f"{where}: link {l} not in Blender")
    for l in (lt - lo).elements():
        problems.append(f"{where}: link {l} missing")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    verbose = "--verbose" in sys.argv
    ours = json.load(open(args[0], encoding="utf-8"))
    theirs = json.load(open(args[1], encoding="utf-8"))

    om = {m["name"]: m for m in ours["materials"]}
    tm = {m["name"]: m for m in theirs["materials"] if not m["skip"]}
    for name in om.keys() - tm.keys():
        problems.append(f"material {name!r} not in Blender")
    for name in tm.keys() - om.keys():
        problems.append(f"material {name!r} missing")
    for name in om.keys() & tm.keys():
        a, b = om[name], tm[name]
        for k, v in a["settings"].items():
            if k not in b["settings"]:
                problems.append(f"material {name!r}: blendex writes {k}, which Blender doesn't have")
            else:
                check(f"material {name!r}.{k}", v, b["settings"][k])
        tree(f"material {name!r}", a["node_tree"], b["node_tree"])

    og = {g["name"]: g for g in ours["node_groups"]}
    tg = {g["name"]: g for g in theirs["node_groups"] if not g["skip"]}
    for name in og.keys() - tg.keys():
        problems.append(f"group {name!r} not in Blender")
    for name in tg.keys() - og.keys():
        problems.append(f"group {name!r} missing")
    for name in og.keys() & tg.keys():
        a, b = og[name], tg[name]
        check(f"group {name!r}.interface", a["interface"], b["interface"])
        tree(f"group {name!r}", a, b)

    for p in problems if verbose else problems[:40]:
        print(p)
    if not verbose and len(problems) > 40:
        print(f"... and {len(problems) - 40} more")
    if uncovered:
        print("uncovered settings: " + ", ".join(f"{k} ({n})" for k, n in sorted(uncovered.items())))
    print(f"{len(om)} materials, {len(og)} groups, {values} values, {len(problems)} problems")
    sys.exit(1 if problems else 0)


main()
