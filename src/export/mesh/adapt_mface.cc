/** \file
 * Meshes written before 2.63 store faces as `MFace` triangles and quads, with their UVs,
 * colors and multires grids on the faces (`fdata`). Blender 5.3 turns each MFace into a
 * face with three or four corners when it loads such a file; this adapter makes the same
 * faces, corners and corner layers. Vertices and edges stay with the legacy adapter.
 * Converted UV maps and colors are left neither active nor render/default, as in 5.3.
 *
 * What the conversion creates and drops is a fact about Blender's result (checked by the
 * oracle on Blender's own 2.5x test files), not a translation of its code.
 */

#include "export/mesh/adapt.h"
#include "export/mesh/rules/rules.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace bx::mesh {

namespace {

constexpr int k_face_smooth = 1 << 0;

/** Edge lookup by unordered vertex pair; the first edge with a pair wins. */
struct EdgeLookup {
  struct Entry {
    uint64_t key;
    int32_t edge;
  };
  util::Vector<Entry, 16> entries;

  static uint64_t key(int32_t a, int32_t b)
  {
    const uint32_t lo = uint32_t(a < b ? a : b), hi = uint32_t(a < b ? b : a);
    return (uint64_t(lo) << 32) | hi;
  }

  void build(const int32_t *edge_verts, int64_t edges)
  {
    entries.resize(int(edges));
    for (int64_t i = 0; i < edges; i++) {
      entries[int(i)] = {key(edge_verts[i * 2], edge_verts[i * 2 + 1]), int32_t(i)};
    }
    /* By key, then by edge index (no ties), so a duplicate pair's first edge leads. */
    std::sort(entries.begin(), entries.end(), [](const Entry &x, const Entry &y) {
      return x.key != y.key ? x.key < y.key : x.edge < y.edge;
    });
  }

  int32_t find(int32_t a, int32_t b) const
  {
    const uint64_t k = key(a, b);
    int lo = 0, hi = entries.size();
    while (lo < hi) {
      const int mid = (lo + hi) / 2;
      if (entries[mid].key < k) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo < entries.size() && entries[lo].key == k ? entries[lo].edge : -1;
  }
};

/** The corner grids of one face's MDisps: `corners` grids of `side²` displacements. */
int64_t face_grid_corners(int64_t totdisp)
{
  for (int lvl = 13; lvl > 0; lvl--) {
    const int64_t side = (int64_t(1) << (lvl - 1)) + 1;
    if (totdisp % (side * side) == 0) {
      return totdisp / (side * side);
    }
  }
  return 0;
}

void face_multires(Ctx &c, CdLayer &l, const util::Vector<int32_t, 16> &face_size)
{
  Mesh &m = c.out;
  Multires &mr = m.multires;
  const Target &t = l.data;
  const int64_t n = t.count < m.faces ? t.count : m.faces;
  /* The grid side comes from the first face with data. */
  for (int64_t f = 0; f < n && mr.grid_size == 0; f++) {
    const int64_t tot = get_int(target_struct(c.f, t, f), "totdisp", 0);
    const int64_t corners = face_grid_corners(tot);
    if (corners > 0) {
      mr.grid_size = int64_t(std::sqrt(double(tot / corners)));
    }
  }
  const int64_t per = mr.grid_size * mr.grid_size;
  m.has_multires = true;
  mr.displacements = ByteBuffer(size_t(m.corners * per) * 12);
  memset(mr.displacements.data(), 0, mr.displacements.size());
  mr.hidden = ByteBuffer(size_t(m.corners * per));
  memset(mr.hidden.data(), 0, mr.hidden.size());
  if (per == 0) {
    return;
  }
  int64_t corner = 0, odd = 0;
  for (int64_t f = 0; f < m.faces; f++) {
    const int64_t size = face_size[int(f)];
    if (f < n) {
      const StructView md = target_struct(c.f, t, f);
      const int64_t tot = get_int(md, "totdisp", 0);
      const int64_t corners = face_grid_corners(tot);
      const int64_t side = corners > 0 ? int64_t(std::sqrt(double(tot / corners))) : 0;
      const std::optional<FieldView> disps = md.field("disps");
      const Target dt = disps ? disps->deref() : Target();
      if (side == mr.grid_size && corners == size && dt.shape == Target::Shape::Prims) {
        Column col = element_column(c.f, dt);
        col.comps = 1;
        col.stride = 4;
        col.count = dt.count * dt.components;
        read_column(c.f,
                    col,
                    Prim::F32,
                    size * per * 3,
                    reinterpret_cast<float *>(mr.displacements.data()) +
                        corner * per * 3);
      } else if (tot != 0) {
        odd++;
      }
    }
    corner += size;
  }
  if (odd) {
    m.warn("multires_grid",
           "%lld faces have a grid size other than %lld; their grids are zero",
           (long long)odd,
           (long long)mr.grid_size);
  }
}

} // namespace

bool adapt_mface(Ctx &c, util::Vector<CdLayer, 16> &tess)
{
  Mesh &m = c.out;
  const int64_t totface = get_int(c.me, "totface", 0);
  CdLayer *faces = nullptr;
  for (CdLayer &l : tess) {
    if (!faces && l.info && strcmp(l.info->name, "MFACE") == 0 && l.data.found()) {
      faces = &l;
    }
  }
  if (m.faces != 0 || totface <= 0 || !faces || !m.has_topology) {
    return false;
  }
  const int64_t n = faces->data.count < totface ? faces->data.count : totface;
  const Column v[4] = {member_column(c.f, faces->data, "v1"),
                       member_column(c.f, faces->data, "v2"),
                       member_column(c.f, faces->data, "v3"),
                       member_column(c.f, faces->data, "v4")};
  const Column mat = member_column(c.f, faces->data, "mat_nr");
  const Column flag = member_column(c.f, faces->data, "flag");
  if (!v[0].ok || !v[1].ok || !v[2].ok || !v[3].ok) {
    return false;
  }

  /* Blender discards the face and corner layers before converting. */
  for (CdLayer &l : c.layers) {
    if (l.domain == Domain::Face || l.domain == Domain::Corner) {
      l.claimed = true;
    }
  }
  util::Vector<int32_t, 16> face_size;
  face_size.resize(int(n));
  int64_t corners = 0;
  for (int64_t i = 0; i < n; i++) {
    face_size[int(i)] = column_int(c.f, v[3], i) != 0 ? 4 : 3;
    corners += face_size[int(i)];
  }
  m.faces = n;
  m.corners = corners;
  m.face_offsets = ByteBuffer(size_t(n + 1) * 4);
  m.corner_verts = ByteBuffer(size_t(corners) * 4);
  m.corner_edges = ByteBuffer(size_t(corners) * 4);
  int32_t *off = reinterpret_cast<int32_t *>(m.face_offsets.data());
  int32_t *cv = reinterpret_cast<int32_t *>(m.corner_verts.data());
  int32_t *ce = reinterpret_cast<int32_t *>(m.corner_edges.data());

  EdgeLookup edges;
  edges.build(reinterpret_cast<const int32_t *>(m.edge_verts.data()), m.edges);
  int64_t missing = 0;
  int32_t at = 0;
  for (int64_t i = 0; i < n; i++) {
    off[i] = at;
    const int size = face_size[int(i)];
    int32_t verts[4];
    for (int k = 0; k < size; k++) {
      verts[k] = int32_t(column_int(c.f, v[k], i));
    }
    for (int k = 0; k < size; k++) {
      cv[at + k] = verts[k];
      const int32_t e = edges.find(verts[k], verts[(k + 1) % size]);
      missing += e < 0;
      ce[at + k] = e < 0 ? 0 : e;
    }
    at += size;
  }
  off[n] = at;
  if (missing) {
    m.warn("mface_edge",
           "%lld face corners have no matching edge; they use edge 0",
           (long long)missing);
  }

  Attribute &mi =
      m.add("material_index", Domain::Face, AttrType::Int32, n, "MFace.mat_nr");
  if (mat.ok) {
    read_column(c.f, mat, Prim::I32, n, mi.data.data());
  }
  Attribute &sharp = m.add("sharp_face", Domain::Face, AttrType::Bool, n, "MFace.flag");
  for (int64_t i = 0; i < n; i++) {
    sharp.as<uint8_t>()[i] = !flag.ok || !(column_int(c.f, flag, i) & k_face_smooth);
  }

  for (CdLayer &l : tess) {
    l.claimed = true;
    if (!l.info || !l.data.found()) {
      continue;
    }
    const std::string_view type = l.info->name;
    if (type == "MTFACE") {
      Attribute &uv =
          m.add(l.name, Domain::Corner, AttrType::Float2, corners, "MTFace.uv");
      const Column col = member_column(c.f, l.data, "uv");
      float *o = uv.as<float>();
      for (int64_t i = 0; col.ok && i < n && i < col.count; i++) {
        for (int k = 0; k < face_size[int(i)] * 2; k++) {
          o[off[i] * 2 + k] = float(column_double(c.f, col, i, k));
        }
      }
      /* Blender 5.3 leaves converted UV maps neither active nor render (oracle, 2.57). */
    } else if (type == "MCOL") {
      /* Four MCol per face, stored a, r, g, b with red and blue swapped. */
      Attribute &col =
          m.add(l.name, Domain::Corner, AttrType::ColorByte, corners, "MCol");
      const Column ca = member_column(c.f, l.data, "a");
      const Column cr = member_column(c.f, l.data, "r");
      const Column cg = member_column(c.f, l.data, "g");
      const Column cb = member_column(c.f, l.data, "b");
      uint8_t *o = col.as<uint8_t>();
      for (int64_t i = 0; ca.ok && i < n && (i * 4 + 3) < ca.count; i++) {
        for (int k = 0; k < face_size[int(i)]; k++) {
          uint8_t *e = o + (off[i] + k) * 4;
          e[0] = uint8_t(column_int(c.f, cb, i * 4 + k));
          e[1] = uint8_t(column_int(c.f, cg, i * 4 + k));
          e[2] = uint8_t(column_int(c.f, cr, i * 4 + k));
          e[3] = uint8_t(column_int(c.f, ca, i * 4 + k));
        }
      }
      /* Blender 5.3 leaves converted colors neither active nor default. */
    } else if (type == "MDISPS" && !m.has_multires &&
               !rules::face_mdisps_dropped(c.version, c.subversion))
    {
      face_multires(c, l, face_size);
    }
  }
  c.mface = true;
  return true;
}

} // namespace bx::mesh
