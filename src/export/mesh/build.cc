#include "export/mesh/build.h"

#include "export/mesh/adapt.h"
#include "export/mesh/rules/rules.h"

#include <cstring>

namespace bx::mesh {

CdLayer *Ctx::find_layer(const char *type_name, Domain d)
{
  for (CdLayer &l : layers) {
    if (!l.claimed && l.domain == d && l.info && strcmp(l.info->name, type_name) == 0) {
      return &l;
    }
  }
  return nullptr;
}

CdLayer *Ctx::find_layer_claimed(const char *type_name, Domain d)
{
  for (CdLayer &l : layers) {
    if (l.claimed && l.domain == d && l.info && strcmp(l.info->name, type_name) == 0) {
      return &l;
    }
  }
  return nullptr;
}

void permute_faces(const Ctx &c, Attribute &a)
{
  if (c.face_order.size() == 0 || a.domain != Domain::Face) {
    return;
  }
  const size_t es = size_t(attr_type_bytes(a.type));
  ByteBuffer moved(a.data.size());
  for (int64_t i = 0; i < a.count && i < int64_t(c.face_order.size()); i++) {
    memcpy(moved.data() + size_t(i) * es,
           a.data.data() + size_t(c.face_order[int(i)]) * es,
           es);
  }
  a.data = std::move(moved);
}

int32_t override_reference(const BlendFile &f, int32_t block)
{
  const StructView me = id_view(f, block);
  std::optional<FieldView> id = me.field("id");
  if (!id || id->kind() != MemberKind::Struct) {
    return -1;
  }
  const Target ov = get_ptr(id->as_struct(), "override_library");
  if (ov.shape != Target::Shape::Structs) {
    return -1;
  }
  const Target ref = get_ptr(target_struct(f, ov, 0), "reference");
  return ref.found() ? ref.block : -1;
}

/* Every element stores at least 4 bytes somewhere in the file (a position, an edge's
 * vertex pair, a corner's vertex, a face offset), so larger counts are corrupt. This
 * also bounds every buffer sized from a count, which on wasm32 could wrap size_t. */
static bool counts_plausible(const BlendFile &f, const Mesh &m)
{
  const int64_t limit = int64_t(f.size() / 4);
  for (int64_t n : {m.points, m.edges, m.faces, m.corners}) {
    if (n < 0 || n > limit) {
      return false;
    }
  }
  return true;
}

bool is_exportable_mesh(const BlendFile &f, int32_t block)
{
  const BlockInfo &info = f.blocks()[block];
  return f.id_code(info) == BlockCode::id('M', 'E') && info.library < 0 &&
         f.block_struct_name(info) == "Mesh" && override_reference(f, block) < 0;
}

Mesh export_mesh(const BlendFile &f, int32_t block)
{
  Mesh m;
  m.block = block;
  const BlockInfo &info = f.blocks()[block];
  std::string_view full = f.id_name(info);
  m.name = make_string(full.size() >= 2 ? full.substr(2) : full);
  if (info.library >= 0) {
    m.library = make_string(f.library_path(f.blocks()[info.library]));
  }
  Ctx c(f, id_view(f, block), m);
  m.points = get_int(c.me, "totvert", 0);
  m.edges = get_int(c.me, "totedge", 0);
  m.faces = get_int(c.me, "totpoly", 0);
  m.corners = get_int(c.me, "totloop", 0);
  if (!counts_plausible(f, m)) {
    m.warn("bad_count", "element counts exceed what the file could hold; mesh skipped");
    m.points = m.edges = m.faces = m.corners = 0;
    return m;
  }

  collect_layers(f, c.me, "vdata", Domain::Point, c.layers);
  collect_layers(f, c.me, "edata", Domain::Edge, c.layers);
  collect_layers(f, c.me, "pdata", Domain::Face, c.layers);
  collect_layers(f, c.me, "ldata", Domain::Corner, c.layers);

  const bool storage = c.me.field("attribute_storage").has_value();
  bool topology = false;
  if (storage) {
    topology = adapt_attribute_storage(c, true);
  }
  /* 4.x files can still carry empty legacy layers, so the named layers are tried first.
   */
  if (!topology) {
    topology = adapt_generic_topology(c);
  }
  if (!topology) {
    topology = adapt_legacy_topology(c);
  }
  if (!topology && !m.points && !m.edges && !m.faces && !m.corners) {
    /* An empty mesh may have no layers at all. */
    m.has_topology = true;
    m.face_offsets = ByteBuffer(4);
    memset(m.face_offsets.data(), 0, 4);
  } else if (!topology) {
    m.warn("no_topology", "no supported topology storage was found");
  }
  if (c.legacy) {
    adapt_legacy_attributes(c);
  }
  adapt_generic_layers(c);
  adapt_deform(c);
  adapt_shape_keys(c);
  adapt_metadata(c);

  for (Attribute &a : m.attributes) {
    permute_faces(c, a);
  }
  rules::rename_uv_seam(m);
  if (rules::uv_select_per_map(c.version, c.subversion)) {
    rules::merge_uv_select(m, view(m.uv_active));
  }
  adapt_face_maps(c);

  /* MFace tessellation data is only meaningful when no polygons exist (pre-2.63 files).
   */
  util::Vector<CdLayer, 16> tess;
  collect_layers(f, c.me, "fdata", Domain::Face, tess);
  const int64_t totface = get_int(c.me, "totface", 0);
  for (CdLayer &l : tess) {
    if (totface > 0) {
      add_unsupported(m, l);
      m.unsupported[m.unsupported.size() - 1].has_domain = false;
    }
  }
  for (CdLayer &l : c.layers) {
    /* A layer with no data on an empty domain holds nothing to lose. */
    const bool empty = !l.data.found() && m.domain_size(l.domain) == 0;
    if (!l.claimed && !empty) {
      add_unsupported(m, l);
    }
  }
  rules::rename_duplicates(m);
  collect_names(m);
  return m;
}

} // namespace bx::mesh
