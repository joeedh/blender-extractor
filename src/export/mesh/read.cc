#include "export/mesh/read.h"

#include "format/aliases.h"

#include <cstdio>

namespace bx::mesh {

namespace {

bool same_bits(Prim a, Prim b)
{
  if (a == b) {
    return true;
  }
  auto byteish = [](Prim p) {
    return p == Prim::Char || p == Prim::I8 || p == Prim::U8 || p == Prim::Bool;
  };
  return byteish(a) && byteish(b);
}

void store(Prim dst, uint8_t *out, double dv, int64_t iv, bool is_float)
{
  switch (dst) {
  case Prim::F32: {
    const float v = is_float ? float(dv) : float(iv);
    memcpy(out, &v, 4);
    break;
  }
  case Prim::I32: {
    const int32_t v = is_float ? int32_t(dv) : int32_t(iv);
    memcpy(out, &v, 4);
    break;
  }
  case Prim::I16: {
    const int16_t v = is_float ? int16_t(dv) : int16_t(iv);
    memcpy(out, &v, 2);
    break;
  }
  default:
    *out = uint8_t(is_float ? int64_t(dv) : iv);
    break;
  }
}

bool is_float_prim(Prim p)
{
  return p == Prim::F32 || p == Prim::F64;
}

} // namespace

Column member_column(const BlendFile &f, const Target &t, std::string_view name)
{
  Column c;
  if (t.shape != Target::Shape::Structs) {
    return c;
  }
  const Member *m = find_member_any(f.sdna(), t.struct_index, name);
  if (!m || m->kind != MemberKind::Primitive) {
    return c;
  }
  c.base = t.offset + size_t(m->offset);
  c.stride = f.sdna().struct_at(t.struct_index).size;
  c.count = t.count;
  c.prim = m->prim;
  c.comps = m->elem_size > 0 ? int(m->size / m->elem_size) : 1;
  c.ok = prim_bytes(c.prim) > 0;
  return c;
}

Column element_column(const BlendFile &f, const Target &t)
{
  Column c;
  if (t.shape == Target::Shape::Prims) {
    c.base = t.offset;
    c.prim = t.prim;
    c.comps = t.components;
    c.stride = int64_t(prim_bytes(t.prim)) * t.components;
    c.count = t.count;
    c.ok = c.stride > 0;
    return c;
  }
  if (t.shape != Target::Shape::Structs) {
    return c;
  }
  const StructDef &def = f.sdna().struct_at(t.struct_index);
  Prim prim = Prim::None;
  int64_t total = 0;
  for (const Member &m : f.sdna().members(t.struct_index)) {
    if (m.kind != MemberKind::Primitive ||
        (prim != Prim::None && !same_bits(prim, m.prim)))
    {
      return c;
    }
    prim = prim == Prim::None ? m.prim : prim;
    total += m.size;
  }
  const int psize = prim_bytes(prim);
  if (psize == 0 || total != def.size) {
    return c;
  }
  c.base = t.offset;
  c.prim = prim;
  c.comps = int(def.size / psize);
  c.stride = def.size;
  c.count = t.count;
  c.ok = true;
  return c;
}

int64_t
read_column(const BlendFile &f, const Column &col, Prim dst, int64_t count, void *out)
{
  if (!col.ok) {
    return 0;
  }
  const EndianReader &r = f.reader();
  const int64_t n = col.count < count ? col.count : count;
  const int ssize = prim_bytes(col.prim);
  const int dsize = prim_bytes(dst);
  uint8_t *o = static_cast<uint8_t *>(out);
  if (n <= 0 || !r.in_bounds(col.base, size_t((n - 1) * col.stride + ssize * col.comps)))
  {
    return 0;
  }
  const uint8_t *src = r.bytes().data();
  /* Fast path: same representation and no byte swapping. */
  if (same_bits(col.prim, dst) && (!r.swaps() || ssize == 1)) {
    const size_t elem = size_t(ssize) * col.comps;
    if (col.stride == int64_t(elem)) {
      memcpy(o, src + col.base, elem * size_t(n));
    } else {
      for (int64_t i = 0; i < n; i++) {
        memcpy(o + i * elem, src + col.base + size_t(i * col.stride), elem);
      }
    }
    return n;
  }
  const bool fl = is_float_prim(col.prim);
  for (int64_t i = 0; i < n; i++) {
    for (int c = 0; c < col.comps; c++) {
      const size_t at = col.base + size_t(i * col.stride) + size_t(c * ssize);
      uint8_t *dp = o + (i * col.comps + c) * dsize;
      if (fl) {
        const double v = col.prim == Prim::F32 ? r.get<float>(at) : r.get<double>(at);
        store(dst, dp, v, 0, true);
      } else {
        store(dst, dp, 0, column_int(f, Column{at, 0, 1, col.prim, 1, true}, 0), false);
      }
    }
  }
  return n;
}

int64_t column_int(const BlendFile &f, const Column &col, int64_t i, int comp)
{
  const EndianReader &r = f.reader();
  const size_t at =
      col.base + size_t(i * col.stride) + size_t(comp * prim_bytes(col.prim));
  switch (col.prim) {
  case Prim::Char:
  case Prim::U8:
  case Prim::Bool:
    /* DNA `char` flags and byte channels are unsigned in practice. */
    return r.get<uint8_t>(at);
  case Prim::I8:
    return r.get<int8_t>(at);
  case Prim::I16:
    return r.get<int16_t>(at);
  case Prim::U16:
    return r.get<uint16_t>(at);
  case Prim::I32:
    return r.get<int32_t>(at);
  case Prim::U32:
    return r.get<uint32_t>(at);
  case Prim::I64:
  case Prim::U64:
    return r.get<int64_t>(at);
  case Prim::F32:
    return int64_t(r.get<float>(at));
  case Prim::F64:
    return int64_t(r.get<double>(at));
  default:
    return 0;
  }
}

double column_double(const BlendFile &f, const Column &col, int64_t i, int comp)
{
  const size_t at =
      col.base + size_t(i * col.stride) + size_t(comp * prim_bytes(col.prim));
  if (col.prim == Prim::F32) {
    return f.reader().get<float>(at);
  }
  if (col.prim == Prim::F64) {
    return f.reader().get<double>(at);
  }
  return double(column_int(f, col, i, comp));
}

int64_t get_int(const StructView &s, std::string_view name, int64_t fallback)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Primitive || v->is_array()) {
    return fallback;
  }
  return v->as_int();
}

std::string_view get_str(const StructView &s, std::string_view name)
{
  std::optional<FieldView> v = s.field(name);
  if (!v) {
    return {};
  }
  if (v->is_string()) {
    return v->as_string();
  }
  if (v->kind() == MemberKind::Pointer) {
    /* A `char *` into a raw block (5.x names). */
    Target t = v->deref();
    if (t.found() && t.count > 0) {
      const EndianReader &r = s.file().reader();
      const char *p = reinterpret_cast<const char *>(r.bytes().data() + t.offset);
      return std::string_view(p, strnlen(p, size_t(t.count)));
    }
  }
  return {};
}

Target get_ptr(const StructView &s, std::string_view name)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Pointer || v->is_array()) {
    return {};
  }
  return v->deref();
}

void collect_layers(const BlendFile &f,
                    const StructView &me,
                    const char *member,
                    Domain d,
                    util::Vector<CdLayer, 16> &out)
{
  std::optional<FieldView> cdf = me.field(member);
  if (!cdf || cdf->kind() != MemberKind::Struct) {
    return;
  }
  const StructView cd = cdf->as_struct();
  const int64_t total = get_int(cd, "totlayer", 0);
  const Target layers = get_ptr(cd, "layers");
  if (layers.shape != Target::Shape::Structs) {
    return;
  }
  const int first = int(out.size());
  const int64_t n = total < layers.count ? total : layers.count;
  for (int64_t i = 0; i < n; i++) {
    CdLayer l;
    l.view = target_struct(f, layers, i);
    l.source = member;
    l.domain = d;
    l.type = int(get_int(l.view, "type", -1));
    l.name = get_str(l.view, "name");
    l.data = cd_layer_data(f, l.view, &l.info);
    if (!l.info && !l.data.found()) {
      l.info = cd_type_for_version(l.type, f.header().version);
    }
    l.active = int(get_int(l.view, "active", 0));
    l.active_rnd = int(get_int(l.view, "active_rnd", 0));
    l.flag = int(get_int(l.view, "flag", 0));
    int same = 0;
    for (int j = first; j < int(out.size()); j++) {
      same += out[j].type == l.type;
    }
    l.index_in_type = same;
    out.append(std::move(l));
  }
}

util::string cd_type_label(const CdLayer &l)
{
  if (l.info) {
    return util::string(l.info->name);
  }
  char buf[32];
  snprintf(buf, sizeof(buf), "CD_%d", l.type);
  return util::string(buf);
}

void add_unsupported(Mesh &m, const CdLayer &l)
{
  Unsupported u;
  u.source = util::string(l.source);
  u.type = cd_type_label(l);
  if (l.data.found() && l.data.struct_index >= 0 &&
      l.data.shape == Target::Shape::Structs)
  {
    u.struct_name = make_string(l.view.file().sdna().struct_at(l.data.struct_index).name);
  }
  u.name = make_string(l.name);
  u.domain = l.domain;
  u.count = l.data.found() ? l.data.count : 0;
  m.unsupported.append(std::move(u));
}

} // namespace bx::mesh
