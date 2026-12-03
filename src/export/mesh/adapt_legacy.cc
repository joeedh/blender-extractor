/** \file
 * Meshes written by Blender 2.80 to 3.6: topology and many attributes are packed into the
 * MVert, MEdge, MPoly and MLoop structs. The flag bits are 2.80 DNA facts; which
 * attributes exist afterwards follows Blender 5.3, as checked by the oracle.
 */

#include "export/mesh/adapt.h"
#include "export/mesh/rules/rules.h"

namespace bx::mesh {

namespace {

constexpr int k_select = 1 << 0;
constexpr int k_hide = 1 << 4;
constexpr int k_edge_seam = 1 << 2;
constexpr int k_edge_sharp = 1 << 9;
constexpr int k_poly_smooth = 1 << 0;
constexpr int k_poly_select = 1 << 1;

constexpr int k_cdflag_vert_bweight = 1 << 0;
constexpr int k_cdflag_edge_bweight = 1 << 1;
constexpr int k_cdflag_edge_crease = 1 << 2;

/** Adds a bool attribute from `flag & bit` (or its inverse) if any element is set. */
void flag_attr(Ctx &c,
               const Column &flags,
               int bit,
               bool invert,
               const char *name,
               Domain d,
               const char *source)
{
  if (!flags.ok) {
    return;
  }
  const int64_t n =
      c.out.domain_size(d) < flags.count ? c.out.domain_size(d) : flags.count;
  bool any = false;
  for (int64_t i = 0; i < n && !any; i++) {
    any = ((column_int(c.f, flags, i) & bit) != 0) != invert;
  }
  if (!any) {
    return;
  }
  Attribute &a = c.out.add(name, d, AttrType::Bool, c.out.domain_size(d), source);
  uint8_t *o = a.as<uint8_t>();
  for (int64_t i = 0; i < n; i++) {
    o[i] = ((column_int(c.f, flags, i) & bit) != 0) != invert;
  }
}

bool any_nonzero(Ctx &c, const Column &col)
{
  for (int64_t i = 0; col.ok && i < col.count; i++) {
    if (column_int(c.f, col, i) != 0) {
      return true;
    }
  }
  return false;
}

/** `Mesh.cd_flag`, or for old files the bits Blender sets from the data on load. */
int effective_cd_flag(Ctx &c)
{
  int flag = int(get_int(c.me, "cd_flag", 0));
  if (flag != 0 || !rules::cd_flag_from_data(c.version, c.subversion)) {
    return flag;
  }
  if (CdLayer *verts = c.find_layer_claimed("MVERT", Domain::Point)) {
    if (any_nonzero(c, member_column(c.f, verts->data, "bweight"))) {
      flag |= k_cdflag_vert_bweight;
    }
  }
  if (CdLayer *edges = c.find_layer_claimed("MEDGE", Domain::Edge)) {
    if (any_nonzero(c, member_column(c.f, edges->data, "bweight"))) {
      flag |= k_cdflag_edge_bweight;
    }
    if (any_nonzero(c, member_column(c.f, edges->data, "crease"))) {
      flag |= k_cdflag_edge_crease;
    }
  }
  return flag;
}

/** A `char` weight stored as 0..255, exported as a float in 0..1. */
void byte_weight_attr(
    Ctx &c, const Column &col, const char *name, Domain d, const char *source)
{
  if (!col.ok) {
    return;
  }
  Attribute &a = c.out.add(name, d, AttrType::Float, c.out.domain_size(d), source);
  float *o = a.as<float>();
  const int64_t n = a.count < col.count ? a.count : col.count;
  for (int64_t i = 0; i < n; i++) {
    o[i] = rules::byte_to_unit(int(column_int(c.f, col, i)));
  }
}

} // namespace

bool adapt_legacy_topology(Ctx &c)
{
  CdLayer *verts = c.find_layer("MVERT", Domain::Point);
  CdLayer *edges = c.find_layer("MEDGE", Domain::Edge);
  CdLayer *polys = c.find_layer("MPOLY", Domain::Face);
  CdLayer *loops = c.find_layer("MLOOP", Domain::Corner);
  /* A mesh without faces may legitimately lack the face and corner layers. */
  if (!verts && !edges && !polys && !loops) {
    return false;
  }
  for (CdLayer *l : {verts, edges, polys, loops}) {
    if (l) {
      l->claimed = true;
    }
  }
  Mesh &m = c.out;
  c.legacy = true;
  m.has_topology = true;

  m.edge_verts = ByteBuffer(size_t(m.edges) * 8);
  memset(m.edge_verts.data(), 0, m.edge_verts.size());
  if (edges) {
    Column v1 = member_column(c.f, edges->data, "v1");
    Column v2 = member_column(c.f, edges->data, "v2");
    int32_t *o = reinterpret_cast<int32_t *>(m.edge_verts.data());
    const int64_t n = v1.ok && v2.ok ? (m.edges < v1.count ? m.edges : v1.count) : 0;
    for (int64_t i = 0; i < n; i++) {
      o[i * 2] = int32_t(column_int(c.f, v1, i));
      o[i * 2 + 1] = int32_t(column_int(c.f, v2, i));
    }
    if (n < m.edges) {
      m.warn("short_layer",
             "edge layer has %lld of %lld edges",
             (long long)n,
             (long long)m.edges);
    }
  }

  m.corner_verts = ByteBuffer(size_t(m.corners) * 4);
  m.corner_edges = ByteBuffer(size_t(m.corners) * 4);
  memset(m.corner_verts.data(), 0, m.corner_verts.size());
  memset(m.corner_edges.data(), 0, m.corner_edges.size());
  if (loops) {
    const int64_t a = read_column(c.f,
                                  member_column(c.f, loops->data, "v"),
                                  Prim::I32,
                                  m.corners,
                                  m.corner_verts.data());
    const int64_t b = read_column(c.f,
                                  member_column(c.f, loops->data, "e"),
                                  Prim::I32,
                                  m.corners,
                                  m.corner_edges.data());
    if (a < m.corners || b < m.corners) {
      m.warn("short_layer",
             "corner layer has %lld of %lld corners",
             (long long)a,
             (long long)m.corners);
    }
  }

  util::Vector<int32_t, 16> start, size;
  start.resize(int(m.faces));
  size.resize(int(m.faces));
  for (int64_t i = 0; i < m.faces; i++) {
    start[int(i)] = 0;
    size[int(i)] = 0;
  }
  if (polys) {
    read_column(c.f,
                member_column(c.f, polys->data, "loopstart"),
                Prim::I32,
                m.faces,
                start.data());
    read_column(
        c.f, member_column(c.f, polys->data, "totloop"), Prim::I32, m.faces, size.data());
  }
  m.face_offsets = ByteBuffer(size_t(m.faces + 1) * 4);
  int32_t *off = reinterpret_cast<int32_t *>(m.face_offsets.data());
  rules::legacy_face_order(
      start.data(), size.data(), m.faces, m.corners, c.face_order, off, m);
  return true;
}

void adapt_legacy_attributes(Ctx &c)
{
  Mesh &m = c.out;
  const int cd_flag = effective_cd_flag(c);

  if (CdLayer *verts = c.find_layer_claimed("MVERT", Domain::Point)) {
    const Target &t = verts->data;
    if (t.found()) {
      Attribute &pos =
          m.add("position", Domain::Point, AttrType::Float3, m.points, "MVert.co");
      read_column(c.f, member_column(c.f, t, "co"), Prim::F32, m.points, pos.data.data());
    }
    const Column flag = member_column(c.f, t, "flag");
    flag_attr(c, flag, k_select, false, ".select_vert", Domain::Point, "MVert.flag");
    flag_attr(c, flag, k_hide, false, ".hide_vert", Domain::Point, "MVert.flag");
    if (cd_flag & k_cdflag_vert_bweight) {
      byte_weight_attr(c,
                       member_column(c.f, t, "bweight"),
                       "bevel_weight_vert",
                       Domain::Point,
                       "MVert.bweight");
    }
  }

  if (CdLayer *edges = c.find_layer_claimed("MEDGE", Domain::Edge)) {
    const Target &t = edges->data;
    const Column flag = member_column(c.f, t, "flag");
    flag_attr(c, flag, k_select, false, ".select_edge", Domain::Edge, "MEdge.flag");
    flag_attr(c, flag, k_edge_seam, false, "uv_seam", Domain::Edge, "MEdge.flag");
    flag_attr(c, flag, k_hide, false, ".hide_edge", Domain::Edge, "MEdge.flag");
    flag_attr(c, flag, k_edge_sharp, false, "sharp_edge", Domain::Edge, "MEdge.flag");
    if (cd_flag & k_cdflag_edge_crease) {
      byte_weight_attr(c,
                       member_column(c.f, t, "crease"),
                       "crease_edge",
                       Domain::Edge,
                       "MEdge.crease");
    }
    if (cd_flag & k_cdflag_edge_bweight) {
      byte_weight_attr(c,
                       member_column(c.f, t, "bweight"),
                       "bevel_weight_edge",
                       Domain::Edge,
                       "MEdge.bweight");
    }
  }

  if (CdLayer *polys = c.find_layer_claimed("MPOLY", Domain::Face)) {
    const Target &t = polys->data;
    const Column mat = member_column(c.f, t, "mat_nr");
    if (mat.ok) {
      bool any = false;
      const int64_t n = m.faces < mat.count ? m.faces : mat.count;
      for (int64_t i = 0; i < n && !any; i++) {
        any = column_int(c.f, mat, i) != 0;
      }
      if (any) {
        Attribute &a = m.add(
            "material_index", Domain::Face, AttrType::Int32, m.faces, "MPoly.mat_nr");
        read_column(c.f, mat, Prim::I32, m.faces, a.data.data());
      }
    }
    const Column flag = member_column(c.f, t, "flag");
    flag_attr(c, flag, k_poly_smooth, true, "sharp_face", Domain::Face, "MPoly.flag");
    flag_attr(c, flag, k_poly_select, false, ".select_poly", Domain::Face, "MPoly.flag");
    flag_attr(c, flag, k_hide, false, ".hide_poly", Domain::Face, "MPoly.flag");
  }
}

} // namespace bx::mesh
