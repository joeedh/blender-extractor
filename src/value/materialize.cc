#include "value/materialize.h"

#include "format/cd_types.h"

#include <cmath>
#include <cstdio>

namespace bx {

namespace {

const char *prim_type_name(Prim p)
{
  switch (p) {
  case Prim::Char:
    return "char";
  case Prim::I8:
    return "int8";
  case Prim::U8:
    return "uint8";
  case Prim::I16:
    return "int16";
  case Prim::U16:
    return "uint16";
  case Prim::I32:
    return "int32";
  case Prim::U32:
    return "uint32";
  case Prim::I64:
    return "int64";
  case Prim::U64:
    return "uint64";
  case Prim::F32:
    return "float";
  case Prim::F64:
    return "double";
  case Prim::Bool:
    return "bool";
  case Prim::None:
  case Prim::Void:
    return "void";
  }
  return "void";
}

int prim_bytes(Prim p)
{
  switch (p) {
  case Prim::I16:
  case Prim::U16:
    return 2;
  case Prim::I32:
  case Prim::U32:
  case Prim::F32:
    return 4;
  case Prim::I64:
  case Prim::U64:
  case Prim::F64:
    return 8;
  default:
    return 1;
  }
}

double read_prim(const EndianReader &r, Prim p, size_t off)
{
  switch (p) {
  case Prim::Char:
  case Prim::I8:
    return int8_t(r.u8(off));
  case Prim::U8:
  case Prim::Bool:
    return r.u8(off);
  case Prim::I16:
    return r.i16(off);
  case Prim::U16:
    return r.u16(off);
  case Prim::I32:
    return r.i32(off);
  case Prim::U32:
    return r.u32(off);
  case Prim::I64:
    return double(r.i64(off));
  case Prim::U64:
    return double(r.u64(off));
  case Prim::F32:
    return r.f32(off);
  case Prim::F64:
    return r.f64(off);
  default:
    return 0;
  }
}

void write_prim_value(JsonWriter &w, const EndianReader &r, Prim p, size_t off)
{
  switch (p) {
  case Prim::F32:
    w.value_f32(r.f32(off));
    return;
  case Prim::F64:
    w.value(r.f64(off));
    return;
  case Prim::Bool:
    w.value(r.u8(off) != 0);
    return;
  case Prim::U64:
    w.value(r.u64(off));
    return;
  case Prim::I64:
    w.value(r.i64(off));
    return;
  default:
    w.value(int64_t(read_prim(r, p, off)));
    return;
  }
}

} // namespace

int Materializer::ref_text(const BlendFile &file, int32_t block, char *buf, int cap)
{
  const BlockInfo &b = file.blocks()[block];
  if (b.code.is_id()) {
    const std::string_view name = file.id_name(b);
    if (name.size() >= 2) {
      return snprintf(buf,
                      size_t(cap),
                      "%.2s:%.*s",
                      name.data(),
                      int(name.size() - 2),
                      name.data() + 2);
    }
    char code[5];
    b.code.to_string(code);
    return snprintf(buf, size_t(cap), "%s:", code);
  }
  int n = 0;
  if (b.owner >= 0) {
    n = ref_text(file, b.owner, buf, cap);
    n = n < 0 ? 0 : (n >= cap ? cap - 1 : n);
  }
  return n + snprintf(buf + n, size_t(cap - n), "/0x%llx", (unsigned long long)b.old);
}

void Materializer::write_ref(const Target &t)
{
  char buf[600];
  switch (t.shape) {
  case Target::Shape::Null:
    w_.null();
    return;
  case Target::Shape::Dangling:
    snprintf(buf, sizeof(buf), "0x%llx", (unsigned long long)t.old);
    w_.begin_object();
    w_.field("$dangling", std::string_view(buf));
    w_.end_object();
    return;
  default:
    break;
  }
  const int n = ref_text(file_, t.block, buf, int(sizeof(buf)));
  w_.begin_object();
  w_.field("$ref",
           std::string_view(buf, size_t(n < int(sizeof(buf)) ? n : sizeof(buf) - 1)));
  const BlockInfo &b = file_.blocks()[t.block];
  if (b.library >= 0) {
    w_.field("library", file_.library_path(file_.blocks()[b.library]));
  }
  w_.end_object();
}

void Materializer::write_elided_range(int64_t n, int64_t &head, int64_t &tail) const
{
  if (opts_.full || n <= opts_.max_items) {
    head = n;
    tail = 0;
    return;
  }
  tail = opts_.max_items >= 16 ? 4 : 0;
  head = opts_.max_items - tail;
}

void Materializer::write_scalar(const FieldView &f)
{
  write_prim_value(w_, file_.reader(), f.member().prim, f.offset());
}

void Materializer::write_field(const FieldView &f, int depth)
{
  const Member &m = f.member();
  if (f.is_string()) {
    w_.value(f.as_string());
    return;
  }
  if (f.is_array()) {
    const int64_t n = f.count();
    const bool prims = m.kind == MemberKind::Primitive;
    int64_t head, tail;
    write_elided_range(n, head, tail);
    const bool envelope = head + tail < n;
    if (envelope) {
      w_.begin_object();
      w_.field("$t", prims ? prim_type_name(m.prim) : "array");
      w_.field("n", n);
      w_.key("data");
    }
    w_.begin_array(prims);
    for (int64_t i = 0; i < n; i++) {
      if (i == head) {
        i = n - tail;
        if (i >= n) {
          break;
        }
      }
      write_field(f.element(i), depth);
    }
    w_.end_array();
    if (envelope) {
      w_.key("elided");
      w_.begin_object();
      w_.field("start", head);
      w_.field("end", n - tail);
      w_.end_object();
      w_.end_object();
    }
    return;
  }

  switch (m.kind) {
  case MemberKind::Primitive:
    write_scalar(f);
    return;
  case MemberKind::Struct: {
    const StructView s = f.as_struct();
    if (is_listbase(file_, m.struct_index)) {
      write_list(s, depth);
    } else if (depth > 0) {
      write_struct(s, depth - 1);
    } else {
      w_.begin_object();
      w_.field("$type", s.type_name());
      w_.field("$elided", true);
      w_.end_object();
    }
    return;
  }
  case MemberKind::Pointer:
    if (f.is_function_pointer()) {
      if (f.pointer_value() == 0) {
        w_.null();
      } else {
        w_.begin_object();
        w_.field("$opaque", "function pointer");
        w_.end_object();
      }
      return;
    }
    write_pointer(f.deref(), depth);
    return;
  case MemberKind::Opaque:
    w_.begin_object();
    w_.field("$opaque", file_.sdna().type_name(m.type_index));
    w_.end_object();
    return;
  }
}

void Materializer::write_pointer(const Target &t, int depth)
{
  if (t.shape == Target::Shape::Prims && t.prim == Prim::Char && t.components == 1) {
    /* A `char *` into a raw block is a C string; print it whatever the depth. */
    std::span<const uint8_t> raw = file_.reader().slice(t.offset, size_t(t.count));
    size_t n = 0;
    while (n < raw.size() && raw[n] != 0) {
      n++;
    }
    w_.value(std::string_view(reinterpret_cast<const char *>(raw.data()), n));
    return;
  }
  if (!t.found() || depth <= 0 || file_.blocks()[t.block].code.is_id()) {
    write_ref(t);
    return;
  }
  write_target(t, depth - 1);
}

void Materializer::write_target(const Target &t, int depth)
{
  switch (t.shape) {
  case Target::Shape::Null:
  case Target::Shape::Dangling:
    write_ref(t);
    return;
  case Target::Shape::Structs: {
    if (t.count == 1) {
      write_struct(target_struct(file_, t, 0), depth);
      return;
    }
    int64_t head, tail;
    write_elided_range(t.count, head, tail);
    w_.begin_object();
    w_.field("$t", file_.sdna().struct_at(t.struct_index).name);
    w_.field("n", t.count);
    w_.key("data");
    w_.begin_array();
    for (int64_t i = 0; i < t.count; i++) {
      if (i == head) {
        i = t.count - tail;
        if (i >= t.count) {
          break;
        }
      }
      write_struct(target_struct(file_, t, i), depth);
    }
    w_.end_array();
    if (head + tail < t.count) {
      w_.key("elided");
      w_.begin_object();
      w_.field("start", head);
      w_.field("end", t.count - tail);
      w_.end_object();
    }
    w_.end_object();
    return;
  }
  case Target::Shape::Prims:
    write_prims(t);
    return;
  case Target::Shape::Pointers: {
    const int psize = file_.header().pointer_size;
    w_.begin_array();
    for (int64_t i = 0; i < t.count; i++) {
      const uint64_t old = file_.reader().pointer(t.offset + size_t(i * psize), psize);
      const Target e =
          resolve_target(file_, old, t.owner, t.element_struct, Prim::None, 1, 1);
      write_pointer(e, depth);
    }
    w_.end_array();
    return;
  }
  case Target::Shape::Bytes: {
    char buf[600];
    const int n = ref_text(file_, t.block, buf, int(sizeof(buf)));
    w_.begin_object();
    w_.field("$t", "bytes");
    w_.field("n", t.count);
    w_.field("$ref", std::string_view(buf, size_t(n < int(sizeof(buf)) ? n : 0)));
    w_.end_object();
    return;
  }
  }
}

void Materializer::write_prims(const Target &t)
{
  const EndianReader &r = file_.reader();
  const int esize = prim_bytes(t.prim);
  const int comps = t.components;
  char tname[32];
  if (comps == 1) {
    snprintf(tname, sizeof(tname), "%s", prim_type_name(t.prim));
  } else {
    snprintf(tname, sizeof(tname), "%s[%d]", prim_type_name(t.prim), comps);
  }
  int64_t head, tail;
  write_elided_range(t.count, head, tail);

  w_.begin_object();
  w_.field("$t", std::string_view(tname));
  w_.field("n", t.count);
  w_.key("data");
  w_.begin_array(comps == 1);
  for (int64_t i = 0; i < t.count; i++) {
    if (i == head) {
      i = t.count - tail;
      if (i >= t.count) {
        break;
      }
    }
    const size_t base = t.offset + size_t(i * esize * comps);
    if (comps == 1) {
      write_prim_value(w_, r, t.prim, base);
      continue;
    }
    w_.begin_array(true);
    for (int c = 0; c < comps; c++) {
      write_prim_value(w_, r, t.prim, base + size_t(c * esize));
    }
    w_.end_array();
  }
  w_.end_array();

  if (head + tail < t.count) {
    w_.key("elided");
    w_.begin_object();
    w_.field("start", head);
    w_.field("end", t.count - tail);
    w_.end_object();

    /* Per-component min and max over every element, NaNs skipped. */
    constexpr int max_comps = 16;
    const int sc = comps < max_comps ? comps : max_comps;
    double lo[max_comps], hi[max_comps];
    bool any[max_comps] = {};
    for (int64_t i = 0; i < t.count; i++) {
      const size_t base = t.offset + size_t(i * esize * comps);
      for (int c = 0; c < sc; c++) {
        const double v = read_prim(r, t.prim, base + size_t(c * esize));
        if (std::isnan(v)) {
          continue;
        }
        if (!any[c] || v < lo[c]) {
          lo[c] = v;
        }
        if (!any[c] || v > hi[c]) {
          hi[c] = v;
        }
        any[c] = true;
      }
    }
    w_.key("stats");
    w_.begin_object();
    for (int which = 0; which < 2; which++) {
      w_.key(which == 0 ? "min" : "max");
      const double *vals = which == 0 ? lo : hi;
      if (sc > 1) {
        w_.begin_array(true);
      }
      for (int c = 0; c < sc; c++) {
        if (any[c]) {
          w_.value(vals[c]);
        } else {
          w_.null();
        }
      }
      if (sc > 1) {
        w_.end_array();
      }
    }
    w_.end_object();
  }
  w_.end_object();
}

void Materializer::write_list(const StructView &listbase, int depth)
{
  if (depth <= 0) {
    int64_t n = 0;
    ListIter it(file_, listbase);
    while (it.next().valid()) {
      n++;
    }
    w_.begin_object();
    w_.field("$type", "ListBase");
    w_.field("n", n);
    w_.field("$elided", true);
    w_.end_object();
    return;
  }
  ListIter it(file_, listbase);
  w_.begin_array();
  int64_t shown = 0;
  int64_t skipped = 0;
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    if (!opts_.full && shown >= opts_.max_items) {
      skipped++;
      continue;
    }
    write_struct(item, depth - 1);
    shown++;
  }
  if (skipped > 0) {
    w_.begin_object();
    w_.field("$elided", skipped);
    w_.end_object();
  }
  if (it.dangling() != 0) {
    Target t;
    t.shape = Target::Shape::Dangling;
    t.old = it.dangling();
    write_ref(t);
  }
  w_.end_array();
}

void Materializer::write_cd_layer_data(const StructView &layer,
                                       const FieldView &data,
                                       int depth)
{
  Target t = data.deref();
  if (!t.found() || depth <= 0) {
    write_ref(t);
    return;
  }
  std::optional<FieldView> type = layer.field("type");
  const BlockInfo &b = file_.blocks()[t.block];
  const CdTypeInfo *info =
      type ? cd_type_lookup(int(type->as_int()),
                            file_.header().version,
                            block_is_raw(b) ? std::string_view()
                                            : file_.block_struct_name(b))
           : nullptr;
  if (info && block_is_raw(b) && info->raw_prim != Prim::None) {
    t.shape = Target::Shape::Prims;
    t.prim = info->raw_prim;
    t.components = info->raw_components;
    t.count = b.length / (int64_t(prim_bytes(info->raw_prim)) * info->raw_components);
  }
  write_target(t, depth - 1);
}

void Materializer::write_struct(const StructView &s, int depth)
{
  w_.begin_object();
  w_.field("$type", s.type_name());
  if (s.owner() >= 0) {
    const BlockInfo &ob = file_.blocks()[s.owner()];
    if (size_t(ob.offset) == s.offset() && file_.is_id_struct(s.struct_index())) {
      char buf[600];
      const int n = ref_text(file_, s.owner(), buf, int(sizeof(buf)));
      w_.field("$id", std::string_view(buf, size_t(n < int(sizeof(buf)) ? n : 0)));
      if (ob.library >= 0) {
        w_.field("$library", file_.library_path(file_.blocks()[ob.library]));
      }
    }
  }
  const bool cd_layer = s.type_name() == "CustomDataLayer";
  if (cd_layer) {
    if (std::optional<FieldView> type = s.field("type")) {
      const Target t = s.field("data") ? s.field("data")->deref() : Target{};
      const BlockInfo *b = t.found() ? &file_.blocks()[t.block] : nullptr;
      const CdTypeInfo *info = cd_type_lookup(
          int(type->as_int()),
          file_.header().version,
          b && !block_is_raw(*b) ? file_.block_struct_name(*b) : std::string_view());
      if (info) {
        w_.field("$cd_type", info->name);
      } else if (b) {
        w_.key("$cd_type");
        w_.null();
      }
    }
  }
  for (const Member &m : s.members()) {
    w_.key(m.decl.id);
    const FieldView f = s.field_at(m);
    if (cd_layer && m.decl.id == "data") {
      write_cd_layer_data(s, f, depth);
    } else {
      write_field(f, depth);
    }
  }
  w_.end_object();
}

} // namespace bx
