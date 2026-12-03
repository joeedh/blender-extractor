"""Checks `export mesh` multires displacements against Blender 5.3.

    python tests/oracle/multires/run.py [FILE...] [--list PATHS.txt] [--blender PATH]
                                        [--out DIR] [--verbose]

For each file, Blender saves every multires mesh's grids to a `.btx` file (dump.py), and
blendex exports the meshes. The grids must match as float32 bits, corner by corner. The
hidden bitmap and paint mask are not in `.btx` files and are not checked.

A mesh whose blendex export warns `not_migrated` (Simple multires before 2.92.1) is expected
to differ; it is reported but does not fail. FILE is a corpus name or a path. Outputs go to
build/oracle/multires/, never committed: they derive from the user's private files.
"""

import hashlib
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.dirname(HERE))

from compare import f32, flatten, unwrap  # noqa: E402

CORPUS = os.environ.get("BLENDEX_CORPUS", "C:/blender/characters")
BLENDER = "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"

# Corpus files with multires, and Blender's own 2.57 file with face MDisps.
DEFAULT = [
    "HandModel.blend",
    "MarbleTest.blend",
    "MresTest2.blend",
    "MultiresBugTests.blend",
    "Ace.blend",
    "Teak.blend",
    "C:/dev/blender/main/tests/files/sculpting/sculpt.blend",
]


def option(flag, default):
    if flag in sys.argv:
        i = sys.argv.index(flag)
        value = sys.argv[i + 1]
        del sys.argv[i : i + 2]
        return value
    return default


def find(name):
    if os.path.isabs(name) or os.path.exists(name):
        return name
    for dirpath, _, files in os.walk(CORPUS):
        if name in files:
            return os.path.join(dirpath, name)
    raise SystemExit(f"not found in {CORPUS}: {name}")


def compare_mesh(mesh, saved):
    """Problems for one mesh: blendex's displacements against the `.btx` tail."""
    mr = mesh["multires"]
    if mr is None:
        return ["blendex wrote no multires"]
    ours = flatten(unwrap(mr["displacements"]))
    with open(saved["btx"], "rb") as f:
        raw = f.read()
    need = len(ours) * 4
    if saved["corners"] != mesh["counts"]["corners"]:
        return [f"corners {mesh['counts']['corners']} vs {saved['corners']}"]
    if len(raw) < need:
        return [f".btx holds {len(raw)} bytes, fewer than the {need} blendex's grids need"]
    theirs = struct.unpack(f"<{len(ours)}I", raw[len(raw) - need :])
    bad = [i for i, (x, y) in enumerate(zip(ours, theirs)) if f32(x) != y]
    if not bad:
        return []
    per = mr["grid_size"] ** 2 * 3
    corners = sorted({i // per for i in bad})
    return [f"{len(bad)} floats differ, in {len(corners)} corners (first: corner {corners[0]})"]


def main():
    blender = option("--blender", BLENDER)
    out = option("--out", os.path.join(ROOT, "build", "oracle", "multires"))
    listing = option("--list", None)
    verbose = "--verbose" in sys.argv
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    if listing:
        names += [line.strip() for line in open(listing, encoding="utf-8") if line.strip()]
    names = names or DEFAULT
    exe = os.path.join(ROOT, "build", "windows", "src", "blendex.exe")
    failed = 0
    for name in names:
        path = find(name)
        tag = hashlib.sha1(os.path.abspath(path).encode()).hexdigest()[:6]
        dest = os.path.join(out, os.path.splitext(os.path.basename(path))[0] + "-" + tag)
        os.makedirs(dest, exist_ok=True)
        r = subprocess.run([exe, "export", "mesh", path, "--compact"], capture_output=True)
        if r.returncode:
            print(f"FAIL {name}: blendex exited {r.returncode}")
            failed += 1
            continue
        meshes = {m["name"]: m for m in json.loads(r.stdout)["meshes"] if not m.get("library")}
        script = os.path.join(HERE, "dump.py")
        r = subprocess.run(
            [blender, "--background", "--factory-startup", "--python", script, "--", path, dest],
            capture_output=True,
            text=True,
        )
        listing_path = os.path.join(dest, "multires.json")
        if r.returncode or not os.path.exists(listing_path):
            print(f"FAIL {name}: blender exited {r.returncode}\n{r.stderr[-2000:]}")
            failed += 1
            continue
        with open(listing_path, encoding="utf-8") as f:
            saved = json.load(f)
        problems, notes = [], []
        for mesh_name, s in saved.items():
            mesh = meshes.get(mesh_name)
            if mesh is None:
                problems.append(f"{mesh_name}: not in blendex's export")
                continue
            if s["result"] != ["FINISHED"] or not os.path.exists(s["btx"]):
                notes.append(f"{mesh_name}: Blender did not save grids ({s['result']})")
                continue
            found = compare_mesh(mesh, s)
            expected = any(w["code"] == "not_migrated" for w in mesh["warnings"])
            for p in found:
                (notes if expected else problems).append(
                    f"{mesh_name}: {p}" + (" (expected: not_migrated)" if expected else "")
                )
            if not found:
                notes.append(f"{mesh_name}: grid {mesh['multires']['grid_size']} matches")
        status = "FAIL" if problems else "ok  "
        print(f"{status} {name}: {len(saved)} meshes, {len(problems)} problems")
        for line in problems + (notes if verbose else []):
            print("     " + line)
        failed += bool(problems)
    print(f"{len(names) - failed} of {len(names)} files match")
    sys.exit(1 if failed else 0)


main()
