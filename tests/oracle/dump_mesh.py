"""Oracle: writes every mesh of a .blend file as Blender 5.3 sees it, in blendex's model.

Run inside Blender:
    blender --background --factory-startup --python tests/oracle/dump_mesh.py -- FILE OUT.json

Meshes and objects are *linked* from FILE rather than opened, because a file saved in edit
mode otherwise shows empty attributes. Objects are linked too, for vertex group names.
Output is plain JSON arrays (no envelopes); compare.py matches it against `blendex export`.
"""

import json
import os
import sys

import bpy
import numpy as np

DOMAINS = {"POINT": "point", "EDGE": "edge", "FACE": "face", "CORNER": "corner"}

# bpy data_type -> (model type, foreach_get property, components, numpy dtype).
# Values are read into typed numpy buffers, so that float32 bits survive (see grouped()).
TYPES = {
    "BOOLEAN": ("bool", "value", 1, np.bool_),
    "INT8": ("int8", "value", 1, np.int8),
    "INT": ("int32", "value", 1, np.int32),
    "INT32_2D": ("int32x2", "value", 2, np.int32),
    "INT16_2D": ("int16x2", "value", 2, np.int16),
    "FLOAT": ("float", "value", 1, np.float32),
    "FLOAT2": ("float2", "vector", 2, np.float32),
    "FLOAT_VECTOR": ("float3", "vector", 3, np.float32),
    "FLOAT4": ("float4", "value", 4, np.float32),
    "FLOAT_COLOR": ("color_float", "color", 4, np.float32),
    "BYTE_COLOR": ("color_byte", "color_srgb", 4, np.float32),
    "QUATERNION": ("quaternion", "value", 4, np.float32),
    "FLOAT4X4": ("float4x4", "value", 16, np.float32),
}


def grouped(flat, n):
    if hasattr(flat, "dtype") and flat.dtype == np.float32:
        # Blender runs with denormals-are-zero, so converting float32 to a Python float here
        # would flush denormals. Write the bit patterns; compare.py decodes them.
        return {"f32bits": flat.view(np.uint32).tolist()}
    flat = flat.tolist() if hasattr(flat, "tolist") else list(flat)
    if n == 1:
        return flat
    return [flat[i : i + n] for i in range(0, len(flat), n)]


def read(collection, prop, count, comps, dtype):
    buf = np.zeros(count * comps, dtype=dtype)
    if count:
        collection.foreach_get(prop, buf)
    return buf


def read_attribute(attr, count):
    model, prop, comps, dtype = TYPES[attr.data_type]
    flat = read(attr.data, prop, count, comps, dtype)
    if model == "color_byte":
        flat = np.rint(flat.astype(np.float64) * 255.0).astype(np.int32)
    elif model == "bool":
        flat = flat.astype(np.int32)
    return model, grouped(flat, comps)


def domain_size(me, domain):
    return {
        "POINT": len(me.vertices),
        "EDGE": len(me.edges),
        "FACE": len(me.polygons),
        "CORNER": len(me.loops),
    }[domain]


def dump_mesh(me, objects):
    out = {
        "name": me.name,
        "counts": {
            "points": len(me.vertices),
            "edges": len(me.edges),
            "faces": len(me.polygons),
            "corners": len(me.loops),
        },
    }
    ev = read(me.edges, "vertices", len(me.edges), 2, np.int32)
    starts = read(me.polygons, "loop_start", len(me.polygons), 1, np.int32)
    out["topology"] = {
        "edge_verts": grouped(ev, 2),
        "face_offsets": starts.tolist() + [len(me.loops)],
        "corner_verts": grouped(read(me.loops, "vertex_index", len(me.loops), 1, np.int32), 1),
        "corner_edges": grouped(read(me.loops, "edge_index", len(me.loops), 1, np.int32), 1),
    }

    attrs = []
    for a in me.attributes:
        if a.data_type not in TYPES or a.domain not in DOMAINS:
            attrs.append({"name": a.name, "domain": a.domain, "type": a.data_type, "data": None})
            continue
        model, data = read_attribute(a, domain_size(me, a.domain))
        attrs.append({"name": a.name, "domain": DOMAINS[a.domain], "type": model, "data": data})
    out["attributes"] = attrs

    uv = me.uv_layers
    out["uv_maps"] = {
        "names": [u.name for u in uv],
        "active": uv.active.name if uv.active else None,
        "render": next((u.name for u in uv if u.active_render), None),
    }
    ca = me.color_attributes
    out["color_attributes"] = {
        "names": [c.name for c in ca],
        "active": me.attributes.active_color_name or None,
        "default": me.attributes.default_color_name or None,
    }

    users = [ob for ob in objects if ob.data == me]
    groups = max((list(ob.vertex_groups) for ob in users), key=len, default=[])
    active = None
    for ob in users:
        if len(ob.vertex_groups) == len(groups) and ob.vertex_groups.active:
            active = ob.vertex_groups.active.name
            break
    weights = None
    if any(len(v.groups) for v in me.vertices) or groups:
        offsets, gi, gw = [0], [], []
        for v in me.vertices:
            for g in v.groups:
                gi.append(g.group)
                gw.append(g.weight)
            offsets.append(len(gi))
        weights = {"offsets": offsets, "group": gi, "weight": grouped(np.array(gw, dtype=np.float32), 1)}
    out["vertex_groups"] = {
        "names": [g.name for g in groups],
        "active": active,
        "weights": weights,
    }

    keys = None
    if me.shape_keys:
        sk = me.shape_keys
        keys = {
            "relative": bool(sk.use_relative),
            "eval_time": float(np.float32(sk.eval_time)),
            "keys": [],
        }
        for kb in sk.key_blocks:
            co = read(kb.data, "co", len(kb.data), 3, np.float32)
            keys["keys"].append(
                {
                    "name": kb.name,
                    "relative_to": kb.relative_key.name if kb.relative_key else None,
                    "value": float(np.float32(kb.value)),
                    "slider_min": float(np.float32(kb.slider_min)),
                    "slider_max": float(np.float32(kb.slider_max)),
                    "frame": float(np.float32(kb.frame)),
                    "mute": bool(kb.mute),
                    "interpolation": kb.interpolation.removeprefix("KEY_").lower(),
                    "vertex_group": kb.vertex_group or None,
                    "positions": grouped(co, 3),
                }
            )
    out["shape_keys"] = keys
    normals = None
    if len(me.polygons):
        normals = grouped(read(me.corner_normals, "vector", len(me.loops), 3, np.float32), 3)
    out["corner_normals"] = normals
    out["materials"] = [m.name if m else None for m in me.materials]
    return out


def same_path(a, b):
    norm = lambda p: os.path.normcase(os.path.normpath(bpy.path.abspath(p)))
    return norm(a) == norm(b)


def main():
    argv = sys.argv[sys.argv.index("--") + 1 :]
    path, out_path = argv[0], argv[1]
    with bpy.data.libraries.load(path, link=True) as (src, dst):
        dst.meshes = list(src.meshes)
        dst.objects = list(src.objects)
    lib_meshes = [m for m in bpy.data.meshes if m.library is not None]
    lib_objects = [o for o in bpy.data.objects if o.library is not None]
    result = {"file": path, "meshes": []}
    for me in lib_meshes:
        # A mesh that is itself linked into FILE from another file has no data there.
        if same_path(me.library.filepath, path) is False:
            continue
        # A library override's data is rebuilt from its reference; blendex lists it as linked.
        if me.override_library is not None:
            continue
        result["meshes"].append(dump_mesh(me, lib_objects))
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(result, f)


main()
