"""Oracle side of the multires check: saves each mesh's multires grids as Blender 5.3 has
them after loading, using `multires_external_save`.

Run inside Blender:
    blender --background --factory-startup --python tests/oracle/multires/dump.py -- FILE OUTDIR

No Python API reads MDisps, but the operator writes them to a `.btx` file: headers, then
each corner's `totdisp` float3 displacements, in corner order. For every mesh used by an
object with a Multires modifier, this writes `OUTDIR/<n>.btx` and records in
`OUTDIR/multires.json`: {mesh name: {"btx": path, "corners": n, "result": [...]}}.
"""

import json
import os
import sys

import bpy


def main():
    path, out = sys.argv[sys.argv.index("--") + 1 :][:2]
    os.makedirs(out, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=path, load_ui=False)
    result = {}
    for ob in bpy.data.objects:
        if ob.type != "MESH" or ob.library or ob.data.library or ob.data.name in result:
            continue
        mods = [m for m in ob.modifiers if m.type == "MULTIRES"]
        if not mods:
            continue
        me = ob.data
        btx = os.path.join(out, f"{len(result)}.btx")
        if os.path.exists(btx):
            os.remove(btx)
        try:
            with bpy.context.temp_override(
                object=ob, active_object=ob, selected_objects=[ob], selected_editable_objects=[ob]
            ):
                r = bpy.ops.object.multires_external_save(
                    filepath=btx, relative_path=False, modifier=mods[0].name
                )
            status = sorted(r)
        except RuntimeError as e:
            status = [f"error: {e}"]
        result[me.name] = {"btx": btx, "corners": len(me.loops), "result": status}
    with open(os.path.join(out, "multires.json"), "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1)


main()
