"""A minimal .blend reader for the face-map patcher: block headers and the SDNA only.

Handles the old 12-byte header (files before 5.0), which covers the files it patches.
"""

import gzip
import re
import struct


def load_bytes(path):
    data = open(path, "rb").read()
    if data[:2] == b"\x1f\x8b":
        return gzip.decompress(data)
    if data[:4] == b"\x28\xb5\x2f\xfd":
        import compression.zstd as zstd  # Python 3.14+

        return zstd.decompress(data)
    return data


def cstr(raw):
    return raw.split(b"\0", 1)[0].decode("utf-8", "replace")


class Block:
    __slots__ = ("code", "size", "old", "sdna", "nr", "hoff", "doff")


class Blend:
    def __init__(self, data):
        if data[:7] != b"BLENDER" or data[9:12] == b"-01":
            raise SystemExit("only old-style .blend headers are supported")
        self.data = data
        self.ptr = 8 if data[7:8] == b"-" else 4
        self.end = "<" if data[8:9] == b"v" else ">"
        self.pfmt = "Q" if self.ptr == 8 else "I"
        self.header_size = 16 + self.ptr
        self.blocks = []
        off = 12
        while off + self.header_size <= len(data):
            b = Block()
            b.hoff = off
            b.code = data[off : off + 4]
            b.size = self.rd("i", off + 4)
            b.old = self.rd(self.pfmt, off + 8)
            b.sdna, b.nr = struct.unpack_from(self.end + "ii", data, off + 8 + self.ptr)
            b.doff = off + self.header_size
            self.blocks.append(b)
            off = b.doff + b.size
            if b.code == b"ENDB":
                break
        self.by_old = {b.old: b for b in self.blocks if b.code != b"ENDB"}
        self._parse_sdna()

    def rd(self, fmt, off):
        return struct.unpack_from(self.end + fmt, self.data, off)[0]

    def rptr(self, off):
        return self.rd(self.pfmt, off)

    def _parse_sdna(self):
        d = self.data
        o = next(b for b in self.blocks if b.code == b"DNA1").doff + 8  # past "SDNANAME"

        def tag(o, name):
            if d[o : o + 4] != name:
                raise SystemExit(f"bad SDNA: expected {name} at {o}")
            return o + 4

        def strings(o):
            n = self.rd("i", o)
            o += 4
            out = []
            for _ in range(n):
                z = d.index(b"\0", o)
                out.append(d[o:z].decode("latin1"))
                o = z + 1
            return out, (o + 3) & ~3

        names, o = strings(o)
        types, o = strings(tag(o, b"TYPE"))
        o = tag(o, b"TLEN")
        self.tlen = list(struct.unpack_from(self.end + "%dh" % len(types), d, o))
        o = tag((o + 2 * len(types) + 3) & ~3, b"STRC")
        count = self.rd("i", o)
        o += 4
        self.structs = []
        for _ in range(count):
            t, members_count = struct.unpack_from(self.end + "hh", d, o)
            o += 4
            members = []
            for _ in range(members_count):
                mt, mn = struct.unpack_from(self.end + "hh", d, o)
                o += 4
                members.append((types[mt], names[mn]))
            self.structs.append((types[t], members))
        self.struct_index = {s[0]: i for i, s in enumerate(self.structs)}
        self.type_index = {t: i for i, t in enumerate(types)}

    def sizeof(self, type_name):
        return self.tlen[self.type_index[type_name]]

    def _member_size(self, type_name, member):
        size = self.ptr if member.startswith(("*", "(*")) else self.sizeof(type_name)
        for n in re.findall(r"\[(\d+)\]", member):
            size *= int(n)
        return size

    def offsets(self, struct_name):
        """{member: offset} for a struct, keyed by the bare member name."""
        out = {}
        o = 0
        for t, m in self.structs[self.struct_index[struct_name]][1]:
            out[re.sub(r"[*()]", "", re.sub(r"\[.*", "", m))] = o
            o += self._member_size(t, m)
        return out

    def id_name(self, b, struct_name):
        o = b.doff + self.offsets(struct_name)["id"] + self.offsets("ID")["name"]
        return cstr(self.data[o : o + 66])
