"""Run inside Blender 5.3: lists the linked IDs of an opened file.

    blender --background --factory-startup --python dump.py -- FILE OUT.json

Opens FILE (so its libraries load as Blender loads them) and writes, per kind, the IDs
that come from a library: [library absolute path, name]. IDs Blender reports as missing
are left out: it prunes them after loading anyway. Node groups are listed with their tree
type, since blendex exports shader groups only.
"""

import json
import os
import sys

import bpy

# Looked up after loading: open_mainfile frees the data that `bpy.data.meshes` and the
# like pointed at before, and iterating one of those crashes Blender.
KINDS = ["meshes", "objects", "collections", "armatures", "materials", "node_groups"]


def main():
    argv = sys.argv[sys.argv.index("--") + 1 :]
    path, out = argv[0], argv[1]
    bpy.ops.wm.open_mainfile(filepath=path, load_ui=False)
    doc = {"libraries": [], "ids": {}}
    for lib in bpy.data.libraries:
        doc["libraries"].append(
            {"filepath": lib.filepath, "abs": os.path.normpath(bpy.path.abspath(lib.filepath))}
        )
    for kind in KINDS:
        items = []
        for id_ in getattr(bpy.data, kind):
            if id_.library is None or id_.is_missing:
                continue
            entry = [os.path.normpath(bpy.path.abspath(id_.library.filepath)), id_.name]
            if kind == "node_groups":
                entry.append(id_.bl_idname)
            items.append(entry)
        doc["ids"][kind] = items
    with open(out, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


main()
