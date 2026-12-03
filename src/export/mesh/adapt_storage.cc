/** \file
 * Blender 5.x `Mesh.attribute_storage`: an array of `Attribute {name, data_type, domain,
 * storage_type, data}`, each pointing at an `AttributeArray` or an `AttributeSingle`.
 * The enum values below are facts of the 5.x file format (`bke::AttrType`,
 * `bke::AttrDomain`, `bke::AttrStorageType`).
 */

#include "export/mesh/adapt.h"

#include <cstdio>

namespace bx::mesh {

namespace {

bool storage_type(int v, AttrType &out)
{
  static const AttrType table[] = {
      AttrType::Bool,
      AttrType::Int8,
      AttrType::Int16x2,
      AttrType::Int32,
      AttrType::Int32x2,
      AttrType::Float,
      AttrType::Float2,
      AttrType::Float3,
      AttrType::Float4x4,
      AttrType::ColorByte,
      AttrType::ColorFloat,
      AttrType::Quaternion,
      AttrType::String,
      AttrType::Float4,
  };
  if (v < 0 || v >= int(sizeof(table) / sizeof(table[0]))) {
    return false;
  }
  out = table[v];
  return true;
}

const char *storage_type_name(int v)
{
  static const char *names[] = {"Bool",
                                "Int8",
                                "Int16_2D",
                                "Int32",
                                "Int32_2D",
                                "Float",
                                "Float2",
                                "Float3",
                                "Float4x4",
                                "ColorByte",
                                "ColorFloat",
                                "Quaternion",
                                "String",
                                "Float4"};
  return v >= 0 && v < 14 ? names[v] : "unknown";
}

void unsupported(Mesh &m, std::string_view name, int type, int domain, const char *why)
{
  Unsupported u;
  u.source = util::string("attribute_storage");
  char buf[64];
  snprintf(buf, sizeof(buf), "%s(%d)", storage_type_name(type), type);
  u.type = util::string(buf);
  u.name = make_string(name);
  u.has_domain = domain >= 0 && domain <= 3;
  u.domain = u.has_domain ? Domain(domain) : Domain::Point;
  u.struct_name = util::string(why);
  m.unsupported.append(std::move(u));
}

/** Reads one attribute's values into a new model attribute. False if unreadable. */
bool read_attribute(
    Ctx &c, const StructView &attr, std::string_view name, AttrType type, Domain d)
{
  Mesh &m = c.out;
  const AttrTypeInfo &ti = attr_type_info(type);
  const int esize = attr_type_bytes(type);
  const int64_t n = m.domain_size(d);
  const int storage = int(get_int(attr, "storage_type", 0));
  const Target holder = get_ptr(attr, "data");
  const StructView h = holder.shape == Target::Shape::Structs
                           ? target_struct(c.f, holder, 0)
                           : StructView();
  const Target data = h.valid() ? get_ptr(h, "data") : Target();
  if (!data.found()) {
    if (n != 0) {
      return false;
    }
    char nm[160];
    snprintf(nm, sizeof(nm), "%.*s", int(name.size()), name.data());
    m.add(nm, d, type, 0, "attribute_storage");
    return true;
  }
  const int64_t avail = c.f.blocks()[data.block].length / esize;
  const bool single = storage == 1 || get_int(h, "is_single", 0) != 0;
  Column col;
  col.base = data.offset;
  col.prim = ti.prim;
  col.comps = ti.comps;
  col.stride = esize;
  col.count = single ? (avail > 0 ? 1 : 0) : avail;
  col.ok = true;
  if (!single) {
    const int64_t size = get_int(h, "size", avail);
    col.count = size < avail ? size : avail;
  }

  char nm[160];
  snprintf(nm, sizeof(nm), "%.*s", int(name.size()), name.data());
  Attribute &a = m.add(nm, d, type, n, "attribute_storage");
  if (single) {
    if (col.count == 1) {
      read_column(c.f, col, ti.prim, 1, a.data.data());
      for (int64_t i = 1; i < n; i++) {
        memcpy(a.data.data() + size_t(i) * esize, a.data.data(), size_t(esize));
      }
    }
    return true;
  }
  const int64_t got = read_column(c.f, col, ti.prim, n, a.data.data());
  if (got < n) {
    m.warn("short_layer",
           "attribute '%s' has %lld of %lld elements",
           nm,
           (long long)got,
           (long long)n);
  }
  return true;
}

/** Moves a just-read int32 attribute's data into a topology buffer and drops it. */
void take_topology(Mesh &m, ByteBuffer &dst)
{
  Attribute &a = m.attributes[m.attributes.size() - 1];
  dst = std::move(a.data);
  m.attributes.pop_back();
}

} // namespace

bool adapt_attribute_storage(Ctx &c, bool want_topology)
{
  Mesh &m = c.out;
  std::optional<FieldView> sf = c.me.field("attribute_storage");
  if (!sf || sf->kind() != MemberKind::Struct) {
    return false;
  }
  const StructView storage = sf->as_struct();
  const Target attrs = get_ptr(storage, "dna_attributes");
  const int64_t num = get_int(storage, "dna_attributes_num", 0);
  if (attrs.shape != Target::Shape::Structs || num <= 0) {
    return false;
  }
  bool ev = false, cv = false, ce = false;
  for (int64_t i = 0; i < num && i < attrs.count; i++) {
    const StructView attr = target_struct(c.f, attrs, i);
    const std::string_view name = get_str(attr, "name");
    const int type_num = int(get_int(attr, "data_type", -1));
    const int domain = int(get_int(attr, "domain", -1));
    AttrType type;
    if (!storage_type(type_num, type) || type == AttrType::String || domain < 0 ||
        domain > 3)
    {
      unsupported(m, name, type_num, domain, "unsupported type or domain");
      continue;
    }
    const Domain d = Domain(domain);
    if (!read_attribute(c, attr, name, type, d)) {
      unsupported(m, name, type_num, domain, "data not found");
      continue;
    }
    if (!want_topology) {
      continue;
    }
    if (name == ".edge_verts" && d == Domain::Edge && type == AttrType::Int32x2) {
      take_topology(m, m.edge_verts);
      ev = true;
    } else if (name == ".corner_vert" && d == Domain::Corner && type == AttrType::Int32) {
      take_topology(m, m.corner_verts);
      cv = true;
    } else if (name == ".corner_edge" && d == Domain::Corner && type == AttrType::Int32) {
      take_topology(m, m.corner_edges);
      ce = true;
    }
  }
  if (!want_topology || !(ev || cv || ce)) {
    return false;
  }
  if (!ev) {
    m.edge_verts = ByteBuffer(size_t(m.edges) * 8);
    memset(m.edge_verts.data(), 0, m.edge_verts.size());
  }
  for (ByteBuffer *b : {cv ? nullptr : &m.corner_verts, ce ? nullptr : &m.corner_edges}) {
    if (b) {
      *b = ByteBuffer(size_t(m.corners) * 4);
      memset(b->data(), 0, b->size());
    }
  }
  m.has_topology = true;
  read_face_offsets(c);
  return true;
}

} // namespace bx::mesh
