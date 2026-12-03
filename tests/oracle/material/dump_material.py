"""Oracle: writes the materials and shader node groups of a .blend file as Blender 5.3
sees them, in the shape of `blendex export material`.

Run inside Blender:
    blender --background --factory-startup --python tests/oracle/material/dump_material.py -- FILE OUT.json

Node and material settings are read generically from RNA: every property that a node
type adds to the base node class. compare.py matches the output against blendex's.
"""

import json
import math
import sys

import bpy

# Node members written as their own keys, or not compared at all.
NODE_BASE = set(p.identifier for p in bpy.types.ShaderNode.bl_rna.properties) | {
    "rna_type", "internal_links", "inputs", "outputs", "dimensions", "bl_static_type",
}
MATERIAL_SKIP = {
    "rna_type", "name", "name_full", "id_type", "session_uid", "is_evaluated", "original",
    "users", "use_fake_user", "use_extra_user", "is_embedded_data", "is_linked_packed",
    "is_missing", "is_runtime_data", "is_library_indirect", "library", "library_weak_reference",
    "asset_data", "override_library", "preview", "tag", "is_editmode", "node_tree",
    "animation_data", "grease_pencil", "texture_paint_images", "texture_paint_slots",
    "paint_active_slot", "paint_clone_slot", "cycles", "lineart", "use_preview_world",
    "preview_render_type", "is_package", "filepath",
}


def ref(id_):
    if id_ is None:
        return None
    if id_.library is not None:
        return {"name": id_.name, "library": id_.library.filepath}
    return id_.name


def plain(v):
    """A property value as JSON: IDs as references, vectors as lists, enums lowercased."""
    if isinstance(v, bpy.types.ID):
        return ref(v)
    if isinstance(v, float):
        return v if math.isfinite(v) else str(v)
    if isinstance(v, (bool, int, str)) or v is None:
        return v
    if isinstance(v, set):
        return sorted(s.lower() for s in v)
    try:
        return [plain(x) for x in v]
    except TypeError:
        return None


def is_id_type(rna):
    while rna is not None:
        if rna.identifier == "ID":
            return True
        rna = rna.base
    return False


def props(owner, skip):
    """Every simple RNA property of owner that is not in skip, enums lowercased."""
    out = {}
    for p in owner.bl_rna.properties:
        name = p.identifier
        if name in skip or p.type == "COLLECTION":
            continue
        if p.type == "POINTER" and not is_id_type(p.fixed_type):
            v = getattr(owner, name, None)
            if v is not None and hasattr(v, "bl_rna") and name in ("mapping", "color_ramp"):
                out[name] = nested(v)
            continue
        try:
            v = getattr(owner, name)
        except Exception:
            continue
        if p.type == "ENUM" and isinstance(v, str):
            v = v.lower()
        out[name] = plain(v)
    return out


def nested(v):
    """Curve mappings and color ramps, which several nodes own."""
    if isinstance(v, bpy.types.ColorRamp):
        return {"color_mode": v.color_mode.lower(), "interpolation": v.interpolation.lower(),
                "hue_interpolation": v.hue_interpolation.lower(),
                "elements": [{"position": e.position, "color": list(e.color)} for e in v.elements]}
    if isinstance(v, bpy.types.CurveMapping):
        return {"use_clip": v.use_clip, "clip_min": [v.clip_min_x, v.clip_min_y],
                "clip_max": [v.clip_max_x, v.clip_max_y], "extend": v.extend.lower(),
                "black_level": list(v.black_level), "white_level": list(v.white_level),
                "curves": [[{"location": list(p.location), "handle_type": p.handle_type.lower()}
                            for p in c.points] for c in v.curves]}
    return None


def socket(s):
    out = {"identifier": s.identifier, "name": s.name, "type": s.bl_idname,
           "enabled": s.enabled, "hide": s.hide}
    if hasattr(s, "default_value"):
        out["default_value"] = plain(s.default_value)
    return out


def node(n):
    out = {
        "name": n.name,
        "type": n.bl_idname,
        "label": n.label,
        "parent": n.parent.name if n.parent else None,
        "location": list(n.location),
        "location_absolute": list(n.location_absolute),
        "width": n.width,
        "mute": n.mute,
        "hide": n.hide,
        "inputs": [socket(s) for s in n.inputs],
        "outputs": [socket(s) for s in n.outputs],
        "properties": props(n, NODE_BASE),
    }
    if n.bl_idname == "ShaderNodeGroup":
        out["properties"]["node_tree"] = ref(n.node_tree)
    return out


def link(l):
    return {"from_node": l.from_node.name, "from_socket": l.from_socket.identifier,
            "to_node": l.to_node.name, "to_socket": l.to_socket.identifier,
            "muted": l.is_muted}


def tree(t):
    if t is None:
        return None
    return {"nodes": [node(n) for n in t.nodes], "links": [link(l) for l in t.links]}


def interface(t):
    items = []
    for it in t.interface.items_tree:
        e = {"item_type": it.item_type.lower(), "name": it.name,
             "parent": it.parent.name if it.parent and it.parent.parent else None}
        if it.item_type == "SOCKET":
            e.update({"in_out": it.in_out.lower(), "identifier": it.identifier,
                      "socket_type": it.socket_type,
                      "description": it.description, "hide_value": it.hide_value})
            for k in ("default_value", "min_value", "max_value"):
                if hasattr(it, k):
                    e[k] = plain(getattr(it, k))
        items.append(e)
    return items


def material(m):
    return {"name": m.name, "settings": props(m, MATERIAL_SKIP), "node_tree": tree(m.node_tree),
            "skip": m.library is not None or m.override_library is not None}


def group(t):
    out = {"name": t.name, "interface": interface(t),
           "skip": t.library is not None or t.override_library is not None}
    out.update(tree(t))
    return out


def main():
    argv = sys.argv[sys.argv.index("--") + 1 :]
    path, out = argv
    try:
        bpy.ops.wm.open_mainfile(filepath=path, load_ui=False)
    except RuntimeError as e:
        print(f"open_mainfile reported: {str(e)[:200]}", file=sys.stderr)
    doc = {
        "materials": [material(m) for m in bpy.data.materials],
        "node_groups": [group(t) for t in bpy.data.node_groups if t.bl_idname == "ShaderNodeTree"],
    }
    with open(out, "w", encoding="utf-8") as f:
        json.dump(doc, f, indent=1)


main()
