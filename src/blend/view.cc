#include "blend/view.h"

#include "format/aliases.h"
#include "format/cd_types.h"

namespace bx {

namespace {

int prim_size(Prim p)
{
  switch (p) {
  case Prim::Char:
  case Prim::I8:
  case Prim::U8:
  case Prim::Bool:
    return 1;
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
  case Prim::None:
  case Prim::Void:
    return 0;
  }
  return 0;
}

} // namespace

std::optional<FieldView> StructView::field(std::string_view name) const
{
  if (!valid()) {
    return std::nullopt;
  }
  const Member *m = find_member_any(file_->sdna(), struct_index_, name);
  if (!m) {
    return std::nullopt;
  }
  return field_at(*m);
}

FieldView StructView::field_at(const Member &m) const
{
  return FieldView(file_, &m, offset_ + size_t(m.offset), owner_);
}

int64_t FieldView::element_size() const
{
  /* Size of one element along dimension dim_: elem_size times the remaining dims. */
  int64_t size = member_->elem_size;
  for (int d = dim_ + 1; d < member_->decl.ndims; d++) {
    size *= member_->decl.dims[d];
  }
  return size;
}

FieldView FieldView::element(int64_t i) const
{
  return FieldView(
      file_, member_, offset_ + size_t(i * element_size()), owner_, dim_ + 1);
}

bool FieldView::is_string() const
{
  return member_->kind == MemberKind::Primitive && member_->prim == Prim::Char &&
         dim_ == member_->decl.ndims - 1;
}

std::string_view FieldView::as_string() const
{
  std::span<const uint8_t> raw = file_->reader().slice(offset_, size_t(count()));
  size_t n = 0;
  while (n < raw.size() && raw[n] != 0) {
    n++;
  }
  return std::string_view(reinterpret_cast<const char *>(raw.data()), n);
}

int64_t FieldView::as_int() const
{
  const EndianReader &r = file_->reader();
  switch (member_->prim) {
  case Prim::Char:
  case Prim::I8:
    return int8_t(r.u8(offset_));
  case Prim::U8:
  case Prim::Bool:
    return r.u8(offset_);
  case Prim::I16:
    return r.i16(offset_);
  case Prim::U16:
    return r.u16(offset_);
  case Prim::I32:
    return r.i32(offset_);
  case Prim::U32:
    return r.u32(offset_);
  case Prim::I64:
    return r.i64(offset_);
  case Prim::U64:
    return int64_t(r.u64(offset_));
  case Prim::F32:
    return int64_t(r.f32(offset_));
  case Prim::F64:
    return int64_t(r.f64(offset_));
  case Prim::None:
  case Prim::Void:
    return 0;
  }
  return 0;
}

uint64_t FieldView::as_uint() const
{
  if (member_->prim == Prim::U64) {
    return file_->reader().u64(offset_);
  }
  return uint64_t(as_int());
}

double FieldView::as_double() const
{
  const EndianReader &r = file_->reader();
  switch (member_->prim) {
  case Prim::F32:
    return r.f32(offset_);
  case Prim::F64:
    return r.f64(offset_);
  case Prim::U64:
    return double(r.u64(offset_));
  default:
    return double(as_int());
  }
}

StructView FieldView::as_struct() const
{
  return StructView(file_, member_->struct_index, offset_, owner_);
}

uint64_t FieldView::pointer_value() const
{
  return file_->reader().pointer(offset_, file_->header().pointer_size);
}

Target FieldView::deref() const
{
  const Member &m = *member_;
  int components = 1;
  if (m.decl.paren_pointer) {
    /* `(*co)[3]`: the dims describe one pointee element. */
    for (int d = 0; d < m.decl.ndims; d++) {
      components *= m.decl.dims[d];
    }
  }
  return resolve_target(*file_,
                        pointer_value(),
                        owner_,
                        m.struct_index,
                        file_->sdna().type_prim(m.type_index),
                        components,
                        m.decl.paren_pointer ? 1 : m.decl.pointer_depth);
}

Target resolve_target(const BlendFile &file,
                      uint64_t old,
                      int32_t owner,
                      int declared_struct,
                      Prim declared_prim,
                      int components,
                      int pointer_depth)
{
  Target t;
  t.file = &file;
  t.old = old;
  if (old == 0) {
    return t;
  }
  const bool prefer_id = pointer_depth == 1 && file.is_id_struct(declared_struct);
  const Resolved r = file.resolve(old, owner, prefer_id);
  if (r.state != Resolved::State::Found) {
    t.shape = Target::Shape::Dangling;
    return t;
  }
  const BlockInfo &b = file.blocks()[r.block];
  t.block = r.block;
  t.owner = file.owner_of(r.block);
  t.offset = b.offset;

  if (pointer_depth >= 2) {
    t.shape = Target::Shape::Pointers;
    t.count = b.length / file.header().pointer_size;
    t.element_struct = declared_struct;
    return t;
  }
  if (!block_is_raw(b) && b.sdna_index < file.sdna().struct_count()) {
    /* A typed block: its own struct wins over the declared type (void *, base types). */
    t.shape = Target::Shape::Structs;
    t.struct_index = b.sdna_index;
    t.count = b.count;
    return t;
  }
  if (declared_struct >= 0) {
    const int64_t size = file.sdna().struct_at(declared_struct).size;
    if (size > 0) {
      t.shape = Target::Shape::Structs;
      t.struct_index = declared_struct;
      t.count = b.length / size;
      return t;
    }
  }
  const int psize = prim_size(declared_prim);
  if (psize > 0) {
    t.shape = Target::Shape::Prims;
    t.prim = declared_prim;
    t.components = components;
    t.count = b.length / (int64_t(psize) * components);
    return t;
  }
  t.shape = Target::Shape::Bytes;
  t.count = b.length;
  return t;
}

StructView target_struct(const BlendFile &file, const Target &t, int64_t i)
{
  if (t.shape != Target::Shape::Structs || i < 0 || i >= t.count) {
    return {};
  }
  const int64_t size = file.sdna().struct_at(t.struct_index).size;
  return StructView(&file, t.struct_index, t.offset + size_t(i * size), t.owner);
}

bool is_listbase(const BlendFile &file, int struct_index)
{
  return struct_index >= 0 && file.sdna().struct_at(struct_index).name == "ListBase";
}

ListIter::ListIter(const BlendFile &file, const StructView &listbase)
    : file_(file), owner_(listbase.owner())
{
  if (std::optional<FieldView> first = listbase.field("first")) {
    cur_ = first->pointer_value();
  }
}

StructView ListIter::next()
{
  if (cur_ == 0 || guard_ > file_.blocks().size()) {
    return {};
  }
  guard_++;
  const Target t = resolve_target(file_, cur_, owner_, -1, Prim::None, 1, 1);
  if (t.shape != Target::Shape::Structs) {
    dangling_ = cur_;
    cur_ = 0;
    return {};
  }
  StructView item = target_struct(file_, t, 0);
  /* Every list item starts with its `next` pointer, possibly inside a leading embedded
   * struct: a `NodesModifierData` starts with `ModifierData modifier`. */
  StructView head = item;
  for (int depth = 0; depth < 8; depth++) {
    std::span<const Member> members = head.members();
    if (members.empty() || members[0].offset != 0 ||
        members[0].kind != MemberKind::Struct || members[0].decl.ndims > 0)
    {
      break;
    }
    head = head.field_at(members[0]).as_struct();
  }
  std::span<const Member> members = head.members();
  cur_ =
      !members.empty() && members[0].kind == MemberKind::Pointer && members[0].offset == 0
          ? file_.reader().pointer(item.offset(), file_.header().pointer_size)
          : 0;
  return item;
}

Target
cd_layer_data(const BlendFile &file, const StructView &layer, const CdTypeInfo **info)
{
  if (info) {
    *info = nullptr;
  }
  std::optional<FieldView> data = layer.field("data");
  std::optional<FieldView> type = layer.field("type");
  if (!data) {
    return {};
  }
  Target t = data->deref();
  if (!t.found() || !type) {
    return t;
  }
  const BlockInfo &b = file.blocks()[t.block];
  const CdTypeInfo *ti =
      cd_type_lookup(int(type->as_int()),
                     file.header().version,
                     block_is_raw(b) ? std::string_view() : file.block_struct_name(b));
  if (info) {
    *info = ti;
  }
  if (ti && block_is_raw(b) && ti->raw_prim != Prim::None) {
    t.shape = Target::Shape::Prims;
    t.prim = ti->raw_prim;
    t.components = ti->raw_components;
    t.count = b.length / (int64_t(prim_size(ti->raw_prim)) * ti->raw_components);
  }
  return t;
}

StructView id_view(const BlendFile &file, int32_t block)
{
  const BlockInfo &b = file.blocks()[block];
  if (b.sdna_index < 0 || b.sdna_index >= file.sdna().struct_count()) {
    return {};
  }
  return StructView(&file, b.sdna_index, b.offset, block);
}

} // namespace bx
