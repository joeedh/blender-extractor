/** \file
 * Face maps (files before 4.0.34): an int per face (`CD_FACEMAP`, -1 for none) on the
 * mesh, and a list of names on each object (`Object.fmaps`). Blender 5.3 turns each value
 * into a bool face attribute and then renames it after the face map of that index, object
 * by object. The int layer itself stays hidden. Checked against Blender 5.3 with patched
 * copies of corpus files (docs/plans/m6-coverage.md).
 */

#include "export/mesh/adapt.h"

#include <cstdio>

namespace bx::mesh {

namespace {

constexpr int k_ob_mesh = 1;

/** True if `name` is an attribute (any domain) or a vertex group name of `m`. */
bool name_taken(const Mesh &m, std::string_view name)
{
  for (const Attribute &a : m.attributes) {
    if (view(a.name) == name) {
      return true;
    }
  }
  for (const util::string &g : m.group_names) {
    if (view(g) == name) {
      return true;
    }
  }
  return false;
}

/** Builtin attributes whose domain or type differs from a face bool: a rename to one of
 * these fails even when the attribute does not exist. `sharp_face` is a face bool. */
bool builtin_conflict(std::string_view name)
{
  for (const char *b : {"position",
                        "material_index",
                        ".edge_verts",
                        ".corner_vert",
                        ".corner_edge",
                        "sharp_edge"})
  {
    if (name == b) {
      return true;
    }
  }
  return false;
}

void temp_name(char *buf, size_t size, int64_t v)
{
  snprintf(buf, size, ".temp_face_map_%lld", (long long)v);
}

} // namespace

void adapt_face_maps(Ctx &c)
{
  Mesh &m = c.out;
  CdLayer *layer = nullptr;
  for (CdLayer &l : c.layers) {
    if (l.info && l.domain == Domain::Face && strcmp(l.info->name, "FACEMAP") == 0) {
      l.claimed = true; /* Blender keeps every CD_FACEMAP layer hidden */
      layer = layer ? layer : &l;
    }
  }
  if (!layer || !layer->data.found()) {
    return;
  }
  if (name_taken(m, "face_maps")) {
    m.warn("face_maps", "face maps are hidden: the name 'face_maps' is already used");
    return;
  }
  const Column col = element_column(c.f, layer->data);
  if (!col.ok || col.comps != 1) {
    m.warn("face_maps", "the face map layer could not be read");
    return;
  }

  /* One bool per value that occurs, true on the faces with that value. */
  const int64_t first_new = int64_t(m.attributes.size());
  int64_t last_v = -1;
  int last_index = -1; /* neighbouring faces usually share a value */
  for (int64_t i = 0; i < m.faces; i++) {
    const int64_t src = c.face_order.size() ? c.face_order[int(i)] : i;
    if (src >= col.count) {
      continue;
    }
    const int64_t v = column_int(c.f, col, src);
    if (v == -1) {
      continue;
    }
    if (last_index < 0 || v != last_v) {
      char name[64];
      temp_name(name, sizeof(name), v);
      Attribute *a = m.find(name, Domain::Face);
      if (!a) {
        a = &m.add(name, Domain::Face, AttrType::Bool, m.faces, layer->source);
      }
      last_index = int(a - m.attributes.data());
      last_v = v;
    }
    m.attributes[last_index].as<uint8_t>()[i] = 1;
  }
  if (int64_t(m.attributes.size()) == first_new) {
    return;
  }

  /* Rename `.temp_face_map_<i>` after face map i of each object using the mesh, in file
   * order. A rename fails, leaving the name as it is, when the temporary attribute is
   * already gone or the new name is empty, a conflicting builtin, or taken. */
  const BlendFile &f = c.f;
  for (int32_t b : f.id_blocks()) {
    const BlockInfo &info = f.blocks()[b];
    if (info.code != BlockCode::id('O', 'B') || f.block_struct_name(info) != "Object") {
      continue;
    }
    const StructView ob = id_view(f, b);
    if (get_int(ob, "type", 0) != k_ob_mesh || get_ptr(ob, "data").block != m.block) {
      continue;
    }
    std::optional<FieldView> lb = ob.field("fmaps");
    if (!lb || lb->kind() != MemberKind::Struct) {
      continue;
    }
    ListIter it(f, lb->as_struct());
    int64_t index = 0;
    for (StructView fm = it.next(); fm.valid(); fm = it.next(), index++) {
      char tmp[64];
      temp_name(tmp, sizeof(tmp), index);
      Attribute *a = m.find(tmp, Domain::Face);
      const std::string_view name = get_str(fm, "name");
      if (!a || name.empty() || builtin_conflict(name) || name_taken(m, name)) {
        continue;
      }
      a->name = make_string(name);
    }
  }
}

} // namespace bx::mesh
