#include "export/fields.h"

#include "blend/blend_file.h"

#include <cstring>

namespace bx::exporter {

int64_t get_int(const StructView &s, std::string_view name, int64_t fallback)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Primitive || v->is_array()) {
    return fallback;
  }
  return v->as_int();
}

double get_double(const StructView &s, std::string_view name, double fallback)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Primitive || v->is_array()) {
    return fallback;
  }
  return v->as_double();
}

int get_floats(const StructView &s, std::string_view name, float *out, int n)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Primitive) {
    return 0;
  }
  const Member &m = v->member();
  const int64_t total = m.decl.array_len();
  int i = 0;
  for (; i < n && i < total; i++) {
    /* Each scalar of the (possibly multi-dimensional) array, in storage order. */
    const FieldView e(&s.file(),
                      &m,
                      v->offset() + size_t(i) * size_t(m.elem_size),
                      v->owner(),
                      m.decl.ndims);
    out[i] = float(e.as_double());
  }
  return i;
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

StructView get_struct(const StructView &s, std::string_view name)
{
  std::optional<FieldView> v = s.field(name);
  if (!v || v->kind() != MemberKind::Struct || v->is_array()) {
    return {};
  }
  return v->as_struct();
}

int32_t pointer_array_id(const StructView &s, std::string_view name, int64_t i)
{
  const BlendFile &f = s.file();
  const Target t = get_ptr(s, name);
  const int psize = f.header().pointer_size;
  if (!t.found() || i < 0 || i >= f.blocks()[t.block].length / psize) {
    return -1;
  }
  const size_t at = t.offset + size_t(i * psize);
  const uint64_t old =
      psize == 8 ? f.reader().get<uint64_t>(at) : f.reader().get<uint32_t>(at);
  const Resolved r = f.resolve(old, t.owner, true);
  if (r.state != Resolved::State::Found || !f.blocks()[r.block].code.is_id()) {
    return -1;
  }
  return r.block;
}

StructView pointer_array_struct(const StructView &s, std::string_view name, int64_t i)
{
  const BlendFile &f = s.file();
  const Target t = get_ptr(s, name);
  const int psize = f.header().pointer_size;
  if (!t.found() || i < 0 || i >= f.blocks()[t.block].length / psize) {
    return {};
  }
  const size_t at = t.offset + size_t(i * psize);
  const uint64_t old =
      psize == 8 ? f.reader().get<uint64_t>(at) : f.reader().get<uint32_t>(at);
  const Resolved r = f.resolve(old, t.owner, false);
  if (r.state != Resolved::State::Found) {
    return {};
  }
  const BlockInfo &b = f.blocks()[r.block];
  if (block_is_raw(b)) {
    return {};
  }
  return StructView(&f, b.sdna_index, size_t(b.offset), t.owner);
}

int32_t get_id(const StructView &s, std::string_view name)
{
  const Target t = get_ptr(s, name);
  if (!t.found() || !s.file().blocks()[t.block].code.is_id()) {
    return -1;
  }
  return t.block;
}

bool has_member(const StructView &s, std::string_view name)
{
  return s.valid() && s.field(name).has_value();
}

void list_items(const BlendFile &f,
                const StructView &list,
                util::Vector<StructView, 16> &out)
{
  if (!list.valid()) {
    return;
  }
  ListIter it(f, list);
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    out.append(item);
  }
}

} // namespace bx::exporter
