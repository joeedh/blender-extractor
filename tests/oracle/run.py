"""Runs the mesh oracle over corpus files and prints a pass/fail line per file.

    python tests/oracle/run.py [FILE...] [--list PATHS.txt] [--blender PATH] [--out DIR]
                               [--verbose] [--normals] [--old]

Without files it runs the 10 MVP files (CLAUDE.md). `--old` adds Blender's own pre-2.80
test files listed in old_files.txt (in $BLENDER_TESTS). Outputs go to build/oracle/, which is
never committed: they are derived from the user's private files.
"""

import hashlib
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CORPUS = os.environ.get("BLENDEX_CORPUS", "C:/blender/characters")
BLENDER_TESTS = os.environ.get("BLENDER_TESTS", "C:/dev/blender/main/tests/files")
BLENDER = "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"
MVP = [
    "pipe fox.blend",
    "CharacterBleh.blend",
    "GISphereTestRoom.blend",
    "MarbleTest.blend",
    "cycles test.blend",
    "Worm.blend",
    "BaseMesh2.blend",
    "HandModel.blend",
    "Body3C.blend",
    "NormalMapExample.blend",
]


def find(name):
    if os.path.isabs(name) and os.path.exists(name):
        return name
    for dirpath, _, files in os.walk(CORPUS):
        if name in files:
            return os.path.join(dirpath, name)
    raise SystemExit(f"not found in {CORPUS}: {name}")


def option(flag, default):
    if flag in sys.argv:
        i = sys.argv.index(flag)
        value = sys.argv[i + 1]
        del sys.argv[i : i + 2]
        return value
    return default


def main():
    blender = option("--blender", BLENDER)
    out = option("--out", os.path.join(ROOT, "build", "oracle"))
    verbose = "--verbose" in sys.argv
    # Corner normals for every mesh, which checks the fan code on the whole corpus.
    extra = ["--normals"] if "--normals" in sys.argv else []
    listing = option("--list", None)
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    if listing:
        names += [line.strip() for line in open(listing, encoding="utf-8") if line.strip()]
    if "--old" in sys.argv:
        with open(os.path.join(ROOT, "tests", "oracle", "old_files.txt"), encoding="utf-8") as f:
            rel = [line.strip() for line in f if line.strip() and not line.startswith("#")]
        names += [os.path.join(BLENDER_TESTS, r).replace(os.sep, "/") for r in rel]
    names = names or MVP
    exe = os.path.join(ROOT, "build", "windows", "src", "blendex.exe")
    os.makedirs(out, exist_ok=True)
    failed = 0
    for name in names:
        path = find(name)
        # Two corpus files can share a name, so the outputs carry a hash of the full path.
        tag = hashlib.sha1(os.path.abspath(path).encode()).hexdigest()[:6]
        stem = os.path.splitext(os.path.basename(path))[0] + "-" + tag
        ours = os.path.join(out, stem + ".blendex.json")
        oracle = os.path.join(out, stem + ".oracle.json")
        with open(ours, "wb") as f:
            r = subprocess.run([exe, "export", "mesh", path, "--compact"] + extra, stdout=f)
        if r.returncode:
            print(f"FAIL {name}: blendex exited {r.returncode}")
            failed += 1
            continue
        script = os.path.join(ROOT, "tests", "oracle", "dump_mesh.py")
        r = subprocess.run(
            [blender, "--background", "--factory-startup", "--python", script, "--", path, oracle],
            capture_output=True,
            text=True,
        )
        if r.returncode or not os.path.exists(oracle):
            print(f"FAIL {name}: blender exited {r.returncode}\n{r.stderr[-2000:]}")
            failed += 1
            continue
        args = [sys.executable, os.path.join(ROOT, "tests", "oracle", "compare.py"), ours, oracle]
        r = subprocess.run(args + (["--verbose"] if verbose else []), capture_output=True, text=True)
        lines = r.stdout.strip().splitlines()
        status = "ok  " if r.returncode == 0 else "FAIL"
        print(f"{status} {name}: {lines[-1] if lines else r.stderr[-500:]}")
        for line in lines[:-1]:
            print("     " + line)
        failed += r.returncode != 0
    print(f"{len(names) - failed} of {len(names)} files match")
    sys.exit(1 if failed else 0)


main()
