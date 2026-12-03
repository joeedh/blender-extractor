"""Checks face-map conversion against Blender 5.3, using patched copies of corpus files.

    python tests/oracle/face_maps/run.py [--blender PATH] [--verbose]

No corpus file has face maps, and Blender 5.3 cannot make one, so each case patches a copy
of a corpus file (patch.py). The copies and all outputs go to build/oracle/face_maps/, which
is never committed: they derive from the user's private files. Each case then runs the mesh
oracle (tests/oracle/run.py), and also checks that the expected face-map attributes are in
blendex's output, so a case cannot pass by both sides showing nothing.

The rules being checked are in docs/data-model.md ("Face maps") and
docs/plans/m6-coverage.md.
"""

import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, HERE)

from patch import patch  # noqa: E402

CORPUS = os.environ.get("BLENDEX_CORPUS", "C:/blender/characters")
BLENDER = "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"

# `layer` is an index into the mesh's face CustomData layers. `expect` lists the face bool
# attributes blendex must output; `warn` lists warning codes it must give.
CASES = {
    "e1": {
        "about": "a mesh shared by two objects; negative and unused values",
        "src": "AnimeGirl.blend",
        "mesh": "MESphere.001",
        "layer": 1,
        "fill": [0, 1, 2, -1, -5, 7],
        "objects": {"OBSphere": ["A"], "OBSphere.001": ["P", "Q", "R"]},
        "expect": ["A", "Q", "R", ".temp_face_map_-5", ".temp_face_map_7"],
    },
    "e2": {
        "about": "builtin, empty and repeated names",
        "src": "AnimeGirl.blend",
        "mesh": "MESphere.001",
        "layer": 1,
        "fill": [0, 1, 2, 3, 4, 5, 6, 7, -1],
        "objects": {
            "OBSphere": [
                "UVMap",
                "material_index",
                "sharp_face",
                "sharp_edge",
                "",
                "dup",
                "dup",
                "face_maps",
            ],
            "OBSphere.001": ["U2", "M2", "S2", "E2", "Z2", "D2", "D3", "F2"],
        },
        "expect": ["U2", "M2", "sharp_face", "E2", "Z2", "dup", "D3", "face_maps"],
    },
    "e3": {
        "about": "the name face_maps is already taken, so nothing converts",
        "src": "AnimeGirl.blend",
        "mesh": "MESphere.001",
        "layer": 1,
        "fill": [0, 1, -1],
        "rename_layer": [{"cd": "ldata", "from": "UVMap", "to": "face_maps"}],
        "objects": {"OBSphere": ["A", "B"]},
        "expect": [],
        "warn": ["face_maps"],
    },
    "e4": {
        "about": "a face map named after a vertex group",
        "src": "Ace.blend",
        "mesh": "MEHair",
        "layer": 1,
        "fill": [0, 1, -1],
        "objects": {"OBHair": ["Group", "B"]},
        "expect": [".temp_face_map_0", "B"],
    },
}

# A case re-saved by Blender 5.3: the int layer stays behind as a stale PROP_INT32.
SAVED = {"from": "e1", "expect": CASES["e1"]["expect"], "warn": ["stale_layer"]}


def option(flag, default):
    if flag in sys.argv:
        i = sys.argv.index(flag)
        value = sys.argv[i + 1]
        del sys.argv[i : i + 2]
        return value
    return default


def find(name):
    for dirpath, _, files in os.walk(CORPUS):
        if name in files:
            return os.path.join(dirpath, name)
    raise SystemExit(f"not found in {CORPUS}: {name}")


def check_export(path, case):
    """Problems with blendex's output for one case: missing attributes or warnings."""
    exe = os.path.join(ROOT, "build", "windows", "src", "blendex.exe")
    r = subprocess.run([exe, "export", "mesh", path, "--compact"], capture_output=True)
    if r.returncode:
        return [f"blendex exited {r.returncode}"]
    meshes = json.loads(r.stdout)["meshes"]
    names = {
        a["name"]
        for m in meshes
        for a in m["attributes"]
        if a["domain"] == "face" and a["type"] == "bool"
    }
    codes = {w["code"] for m in meshes for w in m["warnings"]}
    problems = [f"no face attribute '{n}'" for n in case["expect"] if n not in names]
    problems += [f"no '{c}' warning" for c in case.get("warn", []) if c not in codes]
    return problems


def run_case(name, path, case, blender, out, verbose):
    problems = check_export(path, case)
    args = [sys.executable, os.path.join(ROOT, "tests", "oracle", "run.py"), path]
    args += ["--blender", blender, "--out", out] + (["--verbose"] if verbose else [])
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        problems.append("oracle: " + r.stdout.strip())
    elif verbose:
        print(r.stdout.strip())
    print(f"{'FAIL' if problems else 'ok  '} {name}: {case.get('about', '')}")
    for p in problems:
        print("     " + p)
    return not problems


def main():
    blender = option("--blender", BLENDER)
    out = option("--out", os.path.join(ROOT, "build", "oracle", "face_maps"))
    verbose = "--verbose" in sys.argv
    os.makedirs(out, exist_ok=True)
    passed = 0
    for name, case in CASES.items():
        path = os.path.join(out, name + ".blend")
        patch(find(case["src"]), path, case)
        passed += run_case(name, path, case, blender, out, verbose)

    source = os.path.join(out, SAVED["from"] + ".blend")
    saved = os.path.join(out, SAVED["from"] + "_saved.blend")
    save = "import bpy, sys; bpy.ops.wm.save_as_mainfile(filepath=sys.argv[-1])"
    cmd = [blender, "--background", "--factory-startup", source, "--python-expr", save]
    subprocess.run(cmd + ["--", saved], capture_output=True, check=True)
    about = dict(SAVED, about=f"{SAVED['from']} re-saved by Blender")
    passed += run_case(SAVED["from"] + "_saved", saved, about, blender, out, verbose)

    total = len(CASES) + 1
    print(f"{passed} of {total} cases match")
    sys.exit(0 if passed == total else 1)


main()
