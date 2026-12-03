"""Runs the material oracle (materials and shader node groups) over corpus files and
prints a pass/fail line per file.

    python tests/oracle/material/run.py [FILE...] [--list PATHS.txt] [--all]
                                        [--blender PATH] [--out DIR] [--verbose]

Without files it runs the 10 MVP files (CLAUDE.md); --all adds the whole corpus. Outputs
go to build/oracle/material/, never committed: they are derived from the user's private
files. Blender's dumps are kept and reused while the corpus file is unchanged.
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
# Blender 5.3 crashes loading these.
CRASH = {"DragonPrincess.blend", "FemaleCharTest1.blend"}


def option(flag, default):
    if flag in sys.argv:
        i = sys.argv.index(flag)
        value = sys.argv[i + 1]
        del sys.argv[i : i + 2]
        return value
    return default


def corpus_files():
    for dirpath, _, files in os.walk(CORPUS):
        for name in sorted(files):
            if name.endswith(".blend"):
                yield os.path.join(dirpath, name)


def find(name):
    if os.path.isabs(name) and os.path.exists(name):
        return name
    for path in corpus_files():
        if os.path.basename(path) == name:
            return path
    raise SystemExit(f"not found in {CORPUS}: {name}")


def main():
    blender = option("--blender", BLENDER)
    out = option("--out", os.path.join(ROOT, "build", "oracle", "material"))
    verbose = "--verbose" in sys.argv
    listing = option("--list", None)
    exe = os.path.join(ROOT, "build", "windows", "src", "blendex.exe")
    names = [a for a in sys.argv[1:] if not a.startswith("--")]
    if listing:
        names += [line.strip() for line in open(listing, encoding="utf-8") if line.strip()]
    paths = [find(n) for n in (names or MVP)]
    if "--all" in sys.argv:
        paths += [p for p in corpus_files() if p not in paths]
    os.makedirs(out, exist_ok=True)

    failed = skipped = 0
    for path in paths:
        name = os.path.basename(path)
        if name in CRASH:
            print(f"skip {name}: Blender 5.3 crashes loading it")
            skipped += 1
            continue
        tag = hashlib.sha1(os.path.abspath(path).encode()).hexdigest()[:6]
        stem = os.path.join(out, os.path.splitext(name)[0] + "-" + tag)
        ours = f"{stem}.material.json"
        with open(ours, "wb") as f:
            r = subprocess.run([exe, "export", "material", path, "--compact"], stdout=f,
                               stderr=subprocess.PIPE)
        if r.returncode:
            print(f"FAIL {name}: blendex export material failed\n{r.stderr[-500:]}")
            failed += 1
            continue
        oracle = f"{stem}.oracle.json"
        if not os.path.exists(oracle) or os.path.getmtime(oracle) < os.path.getmtime(path):
            r = subprocess.run(
                [blender, "--background", "--factory-startup", "--python-exit-code", "1",
                 "--python", os.path.join(HERE, "dump_material.py"), "--", path, oracle],
                capture_output=True, text=True)
            if r.returncode or not os.path.exists(oracle):
                print(f"FAIL {name}: blender exited {r.returncode}\n{r.stderr[-2000:]}")
                failed += 1
                continue
        args = [sys.executable, os.path.join(HERE, "compare.py"), ours, oracle]
        r = subprocess.run(args + (["--verbose"] if verbose else []), capture_output=True,
                           text=True)
        lines = r.stdout.strip().splitlines()
        status = "ok  " if r.returncode == 0 else "FAIL"
        if r.returncode == 0 and lines and lines[-1].startswith("skipped:"):
            status = "skip"
            skipped += 1
        print(f"{status} {name}: {lines[-1] if lines else r.stderr[-500:]}")
        for line in lines[:-1]:
            print("     " + line)
        failed += r.returncode != 0
    compared = len(paths) - skipped
    print(f"{compared - failed} of {compared} files match; {skipped} skipped")
    sys.exit(1 if failed else 0)


main()
