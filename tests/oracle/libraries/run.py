"""Checks `export KIND FILE --linked` against Blender 5.3 on the corpus files that link
libraries.

    python tests/oracle/libraries/run.py [FILE...] [--blender PATH] [--out DIR] [--verbose]

For each file:

- Blender opens it and lists the linked meshes, objects, collections, armatures,
  materials and shader node groups it loaded (dump.py). blendex's linked entries must be
  the same set of (library, name).
- Each linked entry must equal the entry blendex exports from the library file opened
  directly, apart from the `library` labels. Mesh arrays are compared elided
  (`--max-items 16`, which keeps each array's head, tail and stats); the mesh oracle
  checks library files' meshes in full.

IDs Blender's versioning creates while loading (the `Auto Smooth` and `Realize Instances`
geometry node groups) are not shader groups, so they never enter the comparison. Five of
the files have no library present: they check the `missing` reports only. Outputs go to
build/oracle/libraries/, never committed: they derive from the user's private files.
"""

import hashlib
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
CORPUS = os.environ.get("BLENDEX_CORPUS", "C:/blender/characters")
BLENDER = "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"
EXE = os.path.join(ROOT, "build", "windows", "src", "blendex.exe")

# The corpus files that link libraries.
DEFAULT = [
    "AceScene.blend",
    "Female1.blend",
    "Female2.blend",
    "Jeff/JeffPoses1.blend",
    "Scenes/LineDrawTest1.blend",
    "Scenes/ParasolTest.blend",
    "Scenes/Scene1.blend",
    "Scenes/Scene2 backup 1.blend",
    "Scenes/Scene2.blend",
    "Scenes/StoryBoardTest.blend",
    "Scenes/StoryBoardTest2.blend",
    "Scenes/StoryBoardTest3.blend",
    "Scenes/Test Male Shonen3.blend",
    "Shaders/ToonShaders.blend",
    "ToonAnimTest/Head2BToon.blend",
    "ToonShadingTests.blend",
]

# blendex document kind -> (list key, Blender kind)
LISTS = [
    ("mesh", "meshes", "meshes"),
    ("object", "objects", "objects"),
    ("object", "collections", "collections"),
    ("armature", "armatures", "armatures"),
    ("material", "materials", "materials"),
    ("material", "node_groups", "node_groups"),
]


def option(flag, default):
    if flag in sys.argv:
        i = sys.argv.index(flag)
        value = sys.argv[i + 1]
        del sys.argv[i : i + 2]
        return value
    return default


def norm(p):
    return os.path.normcase(os.path.normpath(p.replace("\\", "/")))


def blendex(*args):
    r = subprocess.run([EXE, *args], capture_output=True)
    if r.returncode:
        raise RuntimeError(f"blendex {' '.join(args)}: {r.stderr.decode()[:500]}")
    return json.loads(r.stdout)


def strip(v):
    """Drops library labels: `{"name", "library"}` refs become names."""
    if isinstance(v, dict):
        if set(v) == {"name", "library"}:
            return v["name"]
        return {k: strip(x) for k, x in v.items() if k != "library"}
    if isinstance(v, list):
        return [strip(x) for x in v]
    return v


class Direct:
    """Exports of library files opened directly, cached per (file, kind)."""

    def __init__(self):
        self.docs = {}

    def entry(self, path, kind, key, name):
        if (path, kind) not in self.docs:
            self.docs[(path, kind)] = blendex("export", kind, path, "--compact", "--max-items", "16")
        for e in self.docs[(path, kind)][key]:
            if e["name"] == name and "library" not in e:
                return e
        return None


def check(path, blender, out, direct, verbose):
    tag = hashlib.sha1(os.path.abspath(path).encode()).hexdigest()[:6]
    dump = os.path.join(out, os.path.splitext(os.path.basename(path))[0] + "-" + tag + ".json")
    r = subprocess.run(
        [blender, "--background", "--factory-startup", "--python",
         os.path.join(HERE, "dump.py"), "--", path, dump],
        capture_output=True, text=True,
    )
    if r.returncode or not os.path.exists(dump):
        return [f"blender exited {r.returncode}: {r.stderr[-500:]}"], []
    with open(dump, encoding="utf-8") as f:
        theirs = json.load(f)

    libs = blendex("query", path, "$libraries", "--compact")
    resolved = {l["path"]: norm(l["resolved"]) for l in libs}
    problems, notes = [], []
    notes.append("libraries: " + ", ".join(f"{l['path']} {l['status']}" for l in libs))
    docs = {}
    for kind, key, bkind in LISTS:
        if kind not in docs:
            docs[kind] = blendex("export", kind, path, "--compact", "--linked", "--max-items", "16")
        ours = {}
        for e in docs[kind][key]:
            if "library" in e:
                ours[(resolved.get(e["library"], norm(e["library"])), e["name"])] = e
        want = set()
        for item in theirs["ids"][bkind]:
            if bkind == "node_groups" and item[2] != "ShaderNodeTree":
                continue
            want.add((norm(item[0]), item[1]))
        for k in sorted(want - set(ours)):
            problems.append(f"{key}: Blender loads {k[1]!r} from {k[0]}, blendex does not")
        for k in sorted(set(ours) - want):
            problems.append(f"{key}: blendex exports {k[1]!r} from {k[0]}, Blender has no such ID")
        same = 0
        for (lib, name), e in sorted(ours.items()):
            d = direct.entry(lib, kind, key, name)
            if d is None:
                problems.append(f"{key}: {name!r} is not in the direct export of {lib}")
            elif strip(e) != strip(d):
                problems.append(f"{key}: {name!r} differs from the direct export of {lib}")
            else:
                same += 1
        notes.append(f"{key}: {len(ours)} linked, {same} equal to their library's export")
    return problems, notes


def main():
    blender = option("--blender", BLENDER)
    out = option("--out", os.path.join(ROOT, "build", "oracle", "libraries"))
    verbose = "--verbose" in sys.argv
    names = [a for a in sys.argv[1:] if not a.startswith("--")] or DEFAULT
    os.makedirs(out, exist_ok=True)
    direct = Direct()
    failed = 0
    for name in names:
        path = name if os.path.isabs(name) else os.path.join(CORPUS, name)
        problems, notes = check(path, blender, out, direct, verbose)
        print(f"{'FAIL' if problems else 'ok  '} {name}: {len(problems)} problems")
        for line in problems[:20] + (notes if verbose else []):
            print("     " + line)
        failed += bool(problems)
    print(f"{len(names) - failed} of {len(names)} files match")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
