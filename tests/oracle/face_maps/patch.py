"""Makes a face-map test file from a copy of a corpus file. The original is never written.

- **Values:** one face CustomData layer of the mesh becomes `CD_FACEMAP` (type 9), and its
  int data is overwritten with `fill`, repeated.
- **Names:** each listed object gets a new `fmaps` list. Its `bFaceMap` blocks are inserted
  as DATA blocks right after the object's block.
- **Renames:** `rename_layer` renames any layer of the mesh, to make a name collide.

Pointing `fmaps` at the object's `defbase` list instead makes Blender free the shared nodes
twice, so the patcher always writes new blocks.
"""

import struct

from blend import Blend, cstr, load_bytes

CD_FACEMAP = 9


def _layers(bf, mesh, cd_member):
    """(offset of each CustomDataLayer, its name) for one CustomData of a mesh."""
    cdo = bf.offsets("CustomData")
    lo = bf.offsets("CustomDataLayer")
    base = mesh.doff + bf.offsets("Mesh")[cd_member]
    count = bf.rd("i", base + cdo["totlayer"])
    if count == 0:
        return []
    block = bf.by_old[bf.rptr(base + cdo["layers"])]
    size = bf.sizeof("CustomDataLayer")
    out = []
    for i in range(count):
        o = block.doff + i * size
        out.append((o, cstr(bf.data[o + lo["name"] : o + lo["name"] + 64])))
    return out


def _face_map_blocks(bf, names, first_old):
    """DATA blocks for a `bFaceMap` list, and the old addresses of its first and last."""
    e, pfmt = bf.end, bf.pfmt
    fmo = bf.offsets("bFaceMap")
    size = bf.sizeof("bFaceMap")
    olds = [first_old + 0x100 * i for i in range(len(names))]
    blob = bytearray()
    for i, name in enumerate(names):
        body = bytearray(size)
        struct.pack_into(e + pfmt, body, fmo["next"], olds[i + 1] if i + 1 < len(olds) else 0)
        struct.pack_into(e + pfmt, body, fmo["prev"], olds[i - 1] if i > 0 else 0)
        enc = name.encode("utf-8")[:63]
        body[fmo["name"] : fmo["name"] + len(enc)] = enc
        header = bytearray(bf.header_size)
        header[0:4] = b"DATA"
        struct.pack_into(e + "i", header, 4, size)
        struct.pack_into(e + pfmt, header, 8, olds[i])
        struct.pack_into(e + "ii", header, 8 + bf.ptr, bf.struct_index["bFaceMap"], 1)
        blob += header + body
    return bytes(blob), (olds[0] if olds else 0), (olds[-1] if olds else 0)


def patch(src, out, case):
    """Writes the patched copy of `src` to `out`. `case` is one entry of run.py's CASES."""
    bf = Blend(load_bytes(src))
    data = bytearray(bf.data)
    e = bf.end
    mesh_offsets = bf.offsets("Mesh")
    face_cd = "pdata" if "pdata" in mesh_offsets else "face_data"
    mesh = next(
        b
        for b in bf.blocks
        if b.code[:2] == b"ME" and b.code[2] == 0 and bf.id_name(b, "Mesh") == case["mesh"]
    )
    faces = bf.rd("i", mesh.doff + mesh_offsets["totpoly"])
    lo = bf.offsets("CustomDataLayer")

    layer = _layers(bf, mesh, face_cd)[case["layer"]][0]
    struct.pack_into(e + "i", data, layer + lo["type"], CD_FACEMAP)
    values = bf.by_old[bf.rptr(layer + lo["data"])]
    fill = case["fill"]
    for f in range(faces):
        struct.pack_into(e + "i", data, values.doff + 4 * f, fill[f % len(fill)])

    for r in case.get("rename_layer", []):
        for o, name in _layers(bf, mesh, r["cd"]):
            if name == r["from"]:
                data[o + lo["name"] : o + lo["name"] + 64] = r["to"].encode().ljust(64, b"\0")

    fmaps = bf.offsets("Object")["fmaps"]
    next_old = max(b.old for b in bf.blocks) + 0x10000
    inserts = {}  # end of an object's block -> the blocks to insert there
    for b in bf.blocks:
        if b.code[:2] != b"OB" or b.code[2] != 0:
            continue
        names = case["objects"].get(bf.id_name(b, "Object"))
        if names is None:
            continue
        blob, first, last = _face_map_blocks(bf, names, next_old)
        next_old += 0x100 * len(names) + 0x10000
        struct.pack_into(e + bf.pfmt * 2, data, b.doff + fmaps, first, last)
        inserts[b.doff + b.size] = blob

    result = bytearray()
    prev = 0
    for pos in sorted(inserts):
        result += data[prev:pos] + inserts[pos]
        prev = pos
    result += data[prev:]
    with open(out, "wb") as f:
        f.write(result)
