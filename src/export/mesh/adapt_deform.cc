/** \file Vertex group weights (MDeformVert) and names, and shape keys (Key/KeyBlock). */

#include "export/mesh/adapt.h"
#include "export/mesh/rules/rules.h"
#include "format/aliases.h"

namespace bx::mesh {

namespace {

/** Appends the `name` of each item of ListBase member `list` of `s` to `out`. */
void list_names(const BlendFile &f,
                const StructView &s,
                const char *list,
                util::Vector<util::string, 8> &out)
{
  std::optional<FieldView> lb = s.field(list);
  if (!lb || lb->kind() != MemberKind::Struct ||
      !is_listbase(f, lb->member().struct_index))
  {
    return;
  }
  ListIter it(f, lb->as_struct());
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    out.append(make_string(get_str(item, "name")));
  }
}

/** Group names from the objects that use mesh block `mesh`: the longest `defbase`, the
 * last such object winning a tie, as Blender's 3.0 conversion does. */
void names_from_objects(Ctx &c, int32_t mesh, int &active)
{
  const BlendFile &f = c.f;
  for (int32_t b : f.id_blocks()) {
    const BlockInfo &info = f.blocks()[b];
    if (info.code != BlockCode::id('O', 'B') || f.block_struct_name(info) != "Object") {
      continue;
    }
    const StructView ob = id_view(f, b);
    if (get_ptr(ob, "data").block != mesh) {
      continue;
    }
    util::Vector<util::string, 8> names;
    list_names(f, ob, "defbase", names);
    if (names.size() >= c.out.group_names.size()) {
      c.out.group_names = std::move(names);
      active = int(get_int(ob, "actdef", 0)) - 1;
    }
  }
}

} // namespace

void adapt_deform(Ctx &c)
{
  Mesh &m = c.out;
  int active = int(get_int(c.me, "vertex_group_active_index", 0)) - 1;
  list_names(c.f, c.me, "vertex_group_names", m.group_names);
  if (m.group_names.size() == 0) {
    names_from_objects(c, m.block, active);
  }
  if (active >= 0 && active < int(m.group_names.size())) {
    m.group_active = m.group_names[active];
  }

  CdLayer *l = c.find_layer("MDEFORMVERT", Domain::Point);
  if (!l) {
    return;
  }
  l->claimed = true;
  const Target &t = l->data;
  if (t.shape != Target::Shape::Structs) {
    return;
  }
  const Sdna &sdna = c.f.sdna();
  const Member *dw = find_member_any(sdna, t.struct_index, "dw");
  const Column tot = member_column(c.f, t, "totweight");
  if (!dw || !tot.ok) {
    m.warn("deform_layout", "MDeformVert lacks dw or totweight; weights skipped");
    return;
  }
  const int64_t n = m.points < t.count ? m.points : t.count;
  int64_t total = 0;
  for (int64_t i = 0; i < n; i++) {
    const int64_t k = column_int(c.f, tot, i);
    total += k > 0 ? k : 0;
  }
  if (total > int64_t(c.f.size() / 8)) { /* an MDeformWeight is 8 bytes */
    m.warn("deform_layout", "weight counts exceed what the file could hold; skipped");
    return;
  }
  m.has_weights = true;
  m.weight_offsets = ByteBuffer(size_t(m.points + 1) * 4);
  m.weight_group = ByteBuffer(size_t(total) * 4);
  m.weight_value = ByteBuffer(size_t(total) * 4);
  int32_t *off = reinterpret_cast<int32_t *>(m.weight_offsets.data());
  int32_t *grp = reinterpret_cast<int32_t *>(m.weight_group.data());
  float *wt = reinterpret_cast<float *>(m.weight_value.data());
  int64_t at = 0, missing = 0;
  for (int64_t i = 0; i < m.points; i++) {
    off[i] = int32_t(at);
    if (i >= n) {
      continue;
    }
    const int64_t k = column_int(c.f, tot, i);
    if (k <= 0) {
      continue;
    }
    const Target ws = target_struct(c.f, t, i).field_at(*dw).deref();
    const Column def_nr = member_column(c.f, ws, "def_nr");
    const Column weight = member_column(c.f, ws, "weight");
    for (int64_t j = 0; j < k; j++) {
      const bool ok = def_nr.ok && weight.ok && j < ws.count;
      grp[at] = ok ? int32_t(column_int(c.f, def_nr, j)) : 0;
      wt[at] = ok ? float(column_double(c.f, weight, j)) : 0.0f;
      missing += !ok;
      at++;
    }
  }
  off[m.points] = int32_t(at);
  if (missing) {
    m.warn("deform_weights", "%lld vertex weights could not be read", (long long)missing);
  }
}

namespace {

/** Reads up to `count` float3 points of a KeyBlock's data into `out`; returns how many.
 */
int64_t read_key_points(Ctx &c, const StructView &b, int64_t count, void *out)
{
  const int64_t totelem = get_int(b, "totelem", 0);
  const Target data = get_ptr(b, "data");
  if (!data.found()) {
    return 0;
  }
  Column col;
  col.base = data.offset;
  col.prim = Prim::F32;
  col.comps = 3;
  col.stride = 12;
  col.count = c.f.blocks()[data.block].length / 12;
  col.count = col.count < totelem ? col.count : totelem;
  col.ok = true;
  return read_column(c.f, col, Prim::F32, count, out);
}

} // namespace

void adapt_shape_keys(Ctx &c)
{
  Mesh &m = c.out;
  const Target key = get_ptr(c.me, "key");
  if (key.shape != Target::Shape::Structs) {
    return;
  }
  const StructView k = target_struct(c.f, key, 0);
  m.has_key = true;
  m.key_relative = (get_int(k, "type", 1) & 1) != 0;
  if (std::optional<FieldView> t = k.field("ctime")) {
    m.key_eval_time = float(t->as_double());
  }
  if (rules::positions_from_refkey(c.version, c.subversion)) {
    const Target ref = get_ptr(k, "refkey");
    Attribute *pos = m.find("position", Domain::Point);
    if (pos && ref.shape == Target::Shape::Structs) {
      read_key_points(c, target_struct(c.f, ref, 0), m.points, pos->data.data());
    }
  }
  std::optional<FieldView> lb = k.field("block");
  if (!lb || lb->kind() != MemberKind::Struct) {
    return;
  }
  util::Vector<StructView, 8> blocks;
  ListIter it(c.f, lb->as_struct());
  for (StructView b = it.next(); b.valid(); b = it.next()) {
    blocks.append(b);
  }
  for (const StructView &b : blocks) {
    ShapeKey sk;
    sk.name = make_string(get_str(b, "name"));
    sk.vertex_group = make_string(get_str(b, "vgroup"));
    const int64_t rel = get_int(b, "relative", 0);
    if (rel >= 0 && rel < int64_t(blocks.size())) {
      sk.relative_to = make_string(get_str(blocks[int(rel)], "name"));
    }
    std::optional<FieldView> v;
    if ((v = b.field("curval"))) {
      sk.value = float(v->as_double());
    }
    if ((v = b.field("slidermin"))) {
      sk.slider_min = float(v->as_double());
    }
    if ((v = b.field("slidermax"))) {
      sk.slider_max = float(v->as_double());
    }
    if ((v = b.field("pos"))) {
      sk.frame = float(v->as_double()) * 100.0f; /* float math, as Blender's RNA does */
    }
    sk.mute = (get_int(b, "flag", 0) & 1) != 0;
    sk.interpolation = int(get_int(b, "type", 0));
    sk.count = m.points;
    sk.positions = ByteBuffer(size_t(m.points) * 12);
    memset(sk.positions.data(), 0, sk.positions.size());
    if (get_ptr(b, "data").found()) {
      const int64_t got = read_key_points(c, b, m.points, sk.positions.data());
      if (got < m.points) {
        m.warn("shape_key_size",
               "shape key '%s' has %lld of %lld points",
               sk.name.c_str(),
               (long long)got,
               (long long)m.points);
      }
    }
    m.shape_keys.append(std::move(sk));
  }
}

} // namespace bx::mesh
