"""Oracle: writes the objects, collections, scenes and armatures of a .blend file as
Blender 5.3 sees them, in the shape of `blendex export object` and `export armature`.

Run inside Blender:
    blender --background --factory-startup --python tests/oracle/scene/dump_scene.py -- FILE OUT.json

The file is opened, not linked, so that scenes and view layers exist and the depsgraph can
evaluate world matrices. compare.py matches the output against blendex's.
"""

import json
import sys

import bpy


def mat(m):
    return [list(row) for row in m]


def ref(id_):
    if id_ is None:
        return None
    if id_.library is not None:
        return {"name": id_.name, "library": id_.library.filepath}
    return id_.name


def lower(s):
    return s.lower() if isinstance(s, str) else s


def constraint(c):
    return {"name": c.name, "type": lower(c.type), "enabled": c.enabled,
            "influence": c.influence}


def color(bc):
    out = {"palette": lower(bc.palette)}
    if bc.palette == "CUSTOM":
        cc = bc.custom
        out["custom"] = {"normal": list(cc.normal), "select": list(cc.select),
                         "active": list(cc.active)}
    return out


def animated(id_):
    ad = getattr(id_, "animation_data", None)
    return bool(ad and (ad.action or len(ad.drivers) or len(ad.nla_tracks)))


def pose_bone(pb):
    return {
        "name": pb.name,
        "rotation_mode": lower(pb.rotation_mode),
        "location": list(pb.location),
        "rotation_euler": list(pb.rotation_euler),
        "rotation_quaternion": list(pb.rotation_quaternion),
        "rotation_axis_angle": list(pb.rotation_axis_angle),
        "scale": list(pb.scale),
        "matrix_basis": mat(pb.matrix_basis),
        "custom_shape": ref(pb.custom_shape),
        "color": color(pb.color),
        "constraints": [constraint(c) for c in pb.constraints],
    }


def obj(ob, _unused):
    slots = [{"material": ref(s.material), "link": lower(s.link)} for s in ob.material_slots]
    out = {
        "name": ob.name,
        "library": ob.library.filepath if ob.library else None,
        "type": lower(ob.type),
        "data": None if ob.data is None else {"kind": type(ob.data).__name__, "name": ref(ob.data)},
        "parent": None,
        "parent_inverse": mat(ob.matrix_parent_inverse),
        "rotation_mode": lower(ob.rotation_mode),
        "location": list(ob.location),
        "rotation_euler": list(ob.rotation_euler),
        "rotation_quaternion": list(ob.rotation_quaternion),
        "rotation_axis_angle": list(ob.rotation_axis_angle),
        "scale": list(ob.scale),
        "delta_location": list(ob.delta_location),
        "delta_rotation_euler": list(ob.delta_rotation_euler),
        "delta_rotation_quaternion": list(ob.delta_rotation_quaternion),
        "delta_scale": list(ob.delta_scale),
        "matrix_basis": mat(ob.matrix_basis),
        "matrix_world": None,
        "visibility": {"viewport": not ob.hide_viewport, "render": not ob.hide_render,
                       "select": not ob.hide_select},
        "instance_collection": ref(ob.instance_collection)
        if ob.instance_type == "COLLECTION" else None,
        "material_slots": slots,
        "modifiers": [{"name": m.name, "type": lower(m.type), "show_viewport": m.show_viewport,
                       "show_render": m.show_render} for m in ob.modifiers],
        "constraints": [constraint(c) for c in ob.constraints],
        "animated": animated(ob),
        "pose": [pose_bone(pb) for pb in ob.pose.bones] if ob.pose else None,
    }
    if ob.parent:
        p = {"object": ref(ob.parent), "type": lower(ob.parent_type)}
        if ob.parent_type == "BONE":
            p["bone"] = ob.parent_bone
        if ob.parent_type in ("VERTEX", "VERTEX_3"):
            p["vertices"] = list(ob.parent_vertices)[: 1 if ob.parent_type == "VERTEX" else 3]
        out["parent"] = p
    return out


def collection(c):
    return {
        "name": c.name,
        "library": c.library.filepath if c.library else None,
        "objects": [ref(o) for o in c.objects],
        "children": [ref(ch) for ch in c.children],
        "hide_viewport": c.hide_viewport,
        "hide_render": c.hide_render,
    }


def bone(b):
    return {
        "name": b.name,
        "parent": b.parent.name if b.parent else None,
        "head": list(b.head_local),
        "tail": list(b.tail_local),
        "matrix": mat(b.matrix_local),
        "length": b.length,
        "use_deform": b.use_deform,
        "use_connect": b.use_connect,
        "inherit_rotation": b.use_inherit_rotation,
        "inherit_scale": lower(b.inherit_scale),
        "use_local_location": b.use_local_location,
        "use_relative_parent": b.use_relative_parent,
        "envelope": {"distance": b.envelope_distance, "weight": b.envelope_weight,
                     "head_radius": b.head_radius, "tail_radius": b.tail_radius},
        "bbone_segments": b.bbone_segments,
        "collections": [c.name for c in b.collections],
        "color": color(b.color),
    }


def armature(a):
    return {
        "name": a.name,
        "library": a.library.filepath if a.library else None,
        "bones": [bone(b) for b in a.bones],
        "collections": [{"name": c.name, "parent": c.parent.name if c.parent else None,
                         "visible": c.is_visible} for c in a.collections_all],
        "active_collection": a.collections.active.name if a.collections.active else None,
    }


def unhide_all():
    """Makes Blender evaluate every object: in memory only, after the dump of what is
    stored. Hidden objects and objects in hidden or excluded collections are otherwise
    left unevaluated, with an identity matrix_world."""
    for c in bpy.data.collections:
        c.hide_viewport = False
    for o in bpy.data.objects:
        o.hide_viewport = False

    def walk(lc):
        lc.exclude = False
        lc.hide_viewport = False
        for child in lc.children:
            walk(child)

    for scene in bpy.data.scenes:
        for layer in scene.view_layers:
            walk(layer.layer_collection)


def main():
    argv = sys.argv[sys.argv.index("--") + 1 :]
    path, out = argv
    try:
        bpy.ops.wm.open_mainfile(filepath=path, load_ui=False)
    except RuntimeError as e:
        # Raised for errors Blender reports while loading (stale shape keys, say), even
        # though the file is open. What it shows is still what we compare against.
        print(f"open_mainfile reported: {str(e)[:200]}", file=sys.stderr)

    objects = [o for o in bpy.data.objects]
    doc = {
        "objects": [obj(o, None) for o in objects],
        "collections": [collection(c) for c in bpy.data.collections],
        "scenes": [{"name": s.name, "library": s.library.filepath if s.library else None,
                    "objects": [ref(o) for o in s.collection.objects],
                    "children": [ref(c) for c in s.collection.children]}
                   for s in bpy.data.scenes],
        "armatures": [armature(a) for a in bpy.data.armatures],
    }
    # IDs blendex does not export (linked, or library overrides), for compare.py to drop.
    for kind, ids in (("objects", objects), ("collections", list(bpy.data.collections)),
                      ("armatures", list(bpy.data.armatures))):
        for item, id_ in zip(doc[kind], ids):
            item["skip"] = id_.library is not None or id_.override_library is not None

    unhide_all()
    world = {}
    for scene in bpy.data.scenes:
        for layer in scene.view_layers:
            layer.update()  # creates the layer's depsgraph if it has none
            depsgraph = layer.depsgraph
            if depsgraph is None:
                continue
            for inst in depsgraph.object_instances:
                if not inst.is_instance:
                    world.setdefault(inst.object.original.as_pointer(),
                                     mat(inst.object.matrix_world))
    for item, o in zip(doc["objects"], objects):
        item["matrix_world"] = world.get(o.as_pointer())

    with open(out, "w", encoding="utf-8") as f:
        json.dump(doc, f)


main()
