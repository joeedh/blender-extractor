/** \file
 * CustomData layers that hold one value per element: the generic `PROP_*` attribute
 * layers (all versions), legacy UV maps, and the special layers Blender 5.3 reads as
 * named attributes (paint mask, custom normals, face sets, creases, bevel weights).
 */

#include "export/mesh/adapt.h"
#include "export/mesh/rules/rules.h"

#include <cstdio>
#include <utility>

namespace bx::mesh {

namespace {

struct GenericType {
  const char *cd;
  AttrType type;
  const char *fixed_name; ///< nullptr: use the layer's own name
};

/* `%s` in a fixed name is replaced with the domain: crease_vert, crease_edge. */
const GenericType k_generic[] = {
    {"PROP_FLOAT", AttrType::Float, nullptr},
    {"PROP_INT32", AttrType::Int32, nullptr},
    {"PROP_INT8", AttrType::Int8, nullptr},
    {"PROP_INT32_2D", AttrType::Int32x2, nullptr},
    {"PROP_INT16_2D", AttrType::Int16x2, nullptr},
    {"PROP_FLOAT2", AttrType::Float2, nullptr},
    {"PROP_FLOAT3", AttrType::Float3, nullptr},
    {"PROP_FLOAT4", AttrType::Float4, nullptr},
    {"PROP_FLOAT4X4", AttrType::Float4x4, nullptr},
    {"PROP_QUATERNION", AttrType::Quaternion, nullptr},
    {"PROP_COLOR", AttrType::ColorFloat, nullptr},
    {"PROP_BYTE_COLOR", AttrType::ColorByte, nullptr},
    {"PROP_BOOL", AttrType::Bool, nullptr},
    {"PAINT_MASK", AttrType::Float, ".sculpt_mask"},
    {"SCULPT_FACE_SETS", AttrType::Int32, ".sculpt_face_set"},
    {"CUSTOMLOOPNORMAL", AttrType::Int16x2, "custom_normal"},
    {"BWEIGHT", AttrType::Float, "bevel_weight_%s"},
    {"CREASE", AttrType::Float, "crease_%s"},
};

const char *short_domain(Domain d)
{
  return d == Domain::Point ? "vert" : d == Domain::Edge ? "edge" : domain_name(d);
}

void copy_layer(Ctx &c, CdLayer &l, const GenericType &g)
{
  Mesh &m = c.out;
  const Column col = element_column(c.f, l.data);
  const AttrTypeInfo &ti = attr_type_info(g.type);
  const int64_t n = m.domain_size(l.domain);
  /* Blender converts a special layer (mask, face sets, ...) only if it has data. */
  if (g.fixed_name && !l.data.found()) {
    l.claimed = true;
    return;
  }
  /* A generic layer with null data is normal for an empty domain. */
  const bool empty = !l.data.found() && n == 0;
  if (!empty && (!col.ok || col.comps != ti.comps)) {
    return; /* left unclaimed: reported as unsupported */
  }
  char name[128];
  if (g.fixed_name) {
    snprintf(name, sizeof(name), g.fixed_name, short_domain(l.domain));
  } else {
    snprintf(name, sizeof(name), "%.*s", int(l.name.size()), l.name.data());
  }
  if (empty) {
    m.add(name, l.domain, g.type, 0, l.source);
    l.claimed = true;
    return;
  }
  Attribute &a = m.add(name, l.domain, g.type, n, l.source);
  const int64_t got = read_column(c.f, col, ti.prim, n, a.data.data());
  if (got < n) {
    m.warn("short_layer",
           "layer '%s' has %lld of %lld elements",
           name,
           (long long)got,
           (long long)n);
  }
  if (g.type == AttrType::Bool) {
    uint8_t *b = a.as<uint8_t>();
    for (int64_t i = 0; i < n; i++) {
      b[i] = b[i] != 0;
    }
  }
  if (strcmp(g.cd, "CUSTOMLOOPNORMAL") == 0) {
    a.encoding = util::string("loop_space_int16x2");
  }
  if (strcmp(g.cd, "SCULPT_FACE_SETS") == 0 &&
      rules::face_sets_signed(c.version, c.subversion))
  {
    int32_t *v = a.as<int32_t>();
    for (int64_t i = 0; i < n; i++) {
      v[i] = v[i] < 0 ? -v[i] : v[i];
    }
  }
  l.claimed = true;
}

/** Legacy MLoopUV: the coordinates, plus a `.pn.<name>` pin layer when any are pinned. */
void copy_mloopuv(Ctx &c, CdLayer &l)
{
  Mesh &m = c.out;
  const int64_t n = m.corners;
  char name[128];
  snprintf(name, sizeof(name), "%.*s", int(l.name.size()), l.name.data());
  /* The converted UV map takes a free name among the other corner layers. */
  auto taken = [&](std::string_view s) {
    for (const CdLayer &o : c.layers) {
      if (&o != &l && o.domain == Domain::Corner && o.name == s) {
        return true;
      }
    }
    return false;
  };
  for (int k = 1; taken(name); k++) {
    snprintf(name, sizeof(name), "%.*s.%03d", int(l.name.size()), l.name.data(), k);
  }
  Attribute &a = m.add(name, Domain::Corner, AttrType::Float2, n, "MLoopUV.uv");
  if (l.data.found()) {
    read_column(c.f, member_column(c.f, l.data, "uv"), Prim::F32, n, a.data.data());
  } else {
    /* A UV layer with null data exists with no values. */
    a.count = 0;
    a.data = ByteBuffer();
  }
  const Column flag = member_column(c.f, l.data, "flag");
  constexpr int k_pinned = 1 << 2;
  bool any = false;
  for (int64_t i = 0; flag.ok && i < flag.count && i < n && !any; i++) {
    any = (column_int(c.f, flag, i) & k_pinned) != 0;
  }
  if (any) {
    char pin[140];
    snprintf(pin, sizeof(pin), ".pn.%s", name);
    Attribute &p = m.add(pin, Domain::Corner, AttrType::Bool, n, "MLoopUV.flag");
    for (int64_t i = 0; i < flag.count && i < n; i++) {
      p.as<uint8_t>()[i] = (column_int(c.f, flag, i) & k_pinned) != 0;
    }
  }
  l.claimed = true;
}

/** Skin modifier data (MVertSkin, every version): radius x and y, and the root and loose
 * flags, as three point attributes. */
void copy_skin(Ctx &c, CdLayer &l)
{
  Mesh &m = c.out;
  l.claimed = true;
  if (!l.data.found() || m.find("skin_modifier_radius", Domain::Point)) {
    return;
  }
  const int64_t n = m.points;
  Attribute &radius = m.add(
      "skin_modifier_radius", Domain::Point, AttrType::Float2, n, "MVertSkin.radius");
  const Column rc = member_column(c.f, l.data, "radius");
  for (int64_t i = 0; rc.ok && i < n && i < rc.count; i++) {
    radius.as<float>()[i * 2] = float(column_double(c.f, rc, i, 0));
    radius.as<float>()[i * 2 + 1] = float(column_double(c.f, rc, i, 1));
  }
  const Column flag = member_column(c.f, l.data, "flag");
  constexpr int k_root = 1 << 0;
  constexpr int k_loose = 1 << 1;
  for (const auto &[name, bit] : {std::pair{"skin_modifier_root", k_root},
                                  std::pair{"skin_modifier_loose", k_loose}})
  {
    Attribute &a = m.add(name, Domain::Point, AttrType::Bool, n, "MVertSkin.flag");
    for (int64_t i = 0; flag.ok && i < n && i < flag.count; i++) {
      a.as<uint8_t>()[i] = (column_int(c.f, flag, i) & bit) != 0;
    }
  }
}

} // namespace

void read_face_offsets(Ctx &c)
{
  Mesh &m = c.out;
  m.face_offsets = ByteBuffer(size_t(m.faces + 1) * 4);
  int32_t *off = reinterpret_cast<int32_t *>(m.face_offsets.data());
  memset(off, 0, m.face_offsets.size());
  const Target t = get_ptr(c.me, "poly_offset_indices");
  Column col;
  if (t.found()) {
    col.base = t.offset;
    col.prim = Prim::I32;
    col.stride = 4;
    col.count = c.f.blocks()[t.block].length / 4;
    col.ok = true;
  }
  if (read_column(c.f, col, Prim::I32, m.faces + 1, off) < m.faces + 1 && m.faces > 0) {
    m.warn("face_offsets", "poly_offset_indices is missing or short");
  }
  off[m.faces] = int32_t(m.corners);
}

void adapt_generic_layers(Ctx &c)
{
  for (CdLayer &l : c.layers) {
    if (l.claimed || !l.info) {
      continue;
    }
    if (rules::attributes_in_storage(c.version, c.subversion) &&
        strncmp(l.info->name, "PROP_", 5) == 0)
    {
      /* Blender reads attributes only from attribute storage now; a generic layer left in
       * CustomData (a hidden `face_maps`, say) is invisible to it. */
      l.claimed = true;
      c.out.warn("stale_layer",
                 "ignored %s layer '%.*s' outside attribute storage",
                 l.info->name,
                 int(l.name.size()),
                 l.name.data());
      continue;
    }
    if (strcmp(l.info->name, "MLOOPUV") == 0 && l.domain == Domain::Corner) {
      copy_mloopuv(c, l);
      continue;
    }
    if (strcmp(l.info->name, "MVERT_SKIN") == 0 && l.domain == Domain::Point) {
      copy_skin(c, l);
      continue;
    }
    for (const GenericType &g : k_generic) {
      if (strcmp(l.info->name, g.cd) != 0) {
        continue;
      }
      /* Only the first special layer of a type is converted, and not over an attribute
       * that already has the name; any other stays unsupported. */
      char fixed[64] = "";
      if (g.fixed_name) {
        snprintf(fixed, sizeof(fixed), g.fixed_name, short_domain(l.domain));
      }
      if (!g.fixed_name || !c.out.find(fixed, l.domain)) {
        copy_layer(c, l, g);
      }
      break;
    }
  }
}

bool adapt_generic_topology(Ctx &c)
{
  Mesh &m = c.out;
  CdLayer *ev = nullptr, *cv = nullptr, *ce = nullptr;
  for (CdLayer &l : c.layers) {
    if (l.claimed || !l.info) {
      continue;
    }
    if (l.domain == Domain::Edge && l.name == ".edge_verts") {
      ev = &l;
    }
    if (l.domain == Domain::Corner && l.name == ".corner_vert") {
      cv = &l;
    }
    if (l.domain == Domain::Corner && l.name == ".corner_edge") {
      ce = &l;
    }
  }
  if (!ev && !cv && !ce) {
    return false;
  }
  m.has_topology = true;
  auto fill = [&](CdLayer *l, ByteBuffer &dst, int64_t n, int comps) {
    dst = ByteBuffer(size_t(n) * 4 * comps);
    memset(dst.data(), 0, dst.size());
    if (!l) {
      return;
    }
    l->claimed = true;
    const Column col = element_column(c.f, l->data);
    if (col.comps != comps || read_column(c.f, col, Prim::I32, n, dst.data()) < n) {
      m.warn("short_layer",
             "topology layer '%.*s' is incomplete",
             int(l->name.size()),
             l->name.data());
    }
  };
  fill(ev, m.edge_verts, m.edges, 2);
  fill(cv, m.corner_verts, m.corners, 1);
  fill(ce, m.corner_edges, m.corners, 1);

  read_face_offsets(c);
  return true;
}

} // namespace bx::mesh
