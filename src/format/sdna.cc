#include "format/sdna.h"

#include <cstring>

namespace bx {

uint64_t fnv1a64(std::string_view s)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for (char c : s) {
    h ^= uint8_t(c);
    h *= 0x100000001b3ull;
  }
  return h;
}

/* -------------------------------------------------------------------- */
/* Member declarators */

int64_t MemberDecl::array_len() const
{
  if (paren_pointer) {
    return 1;
  }
  int64_t n = 1;
  for (int i = 0; i < ndims; i++) {
    n *= dims[i];
  }
  return n;
}

static bool is_ident_char(char c)
{
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         c == '_';
}

/* Grammar: ('*')* ident ('[' N ']')*  |  '(' ('*')+ ident ')' ( '(' ... ')' | ('[' N
 * ']')* ) */
bool parse_member_decl(std::string_view name, MemberDecl &out)
{
  out = MemberDecl();
  out.decl = name;
  size_t i = 0;
  const size_t n = name.size();

  if (i < n && name[i] == '(') {
    out.paren_pointer = true;
    i++;
  }
  while (i < n && name[i] == '*') {
    out.pointer_depth++;
    i++;
  }
  const size_t id_start = i;
  while (i < n && is_ident_char(name[i])) {
    i++;
  }
  if (i == id_start) {
    return false;
  }
  out.id = name.substr(id_start, i - id_start);

  if (out.paren_pointer) {
    if (i >= n || name[i] != ')') {
      return false;
    }
    i++;
    if (i < n && name[i] == '(') {
      /* Function pointer: the parameter list is not recorded. */
      return name.back() == ')';
    }
  }

  while (i < n && name[i] == '[') {
    i++;
    int64_t v = 0;
    const size_t num_start = i;
    while (i < n && name[i] >= '0' && name[i] <= '9') {
      v = v * 10 + (name[i] - '0');
      if (v > INT32_MAX) {
        return false;
      }
      i++;
    }
    if (i == num_start || i >= n || name[i] != ']' || out.ndims == 4) {
      return false;
    }
    out.dims[out.ndims++] = int32_t(v);
    i++;
  }
  return i == n;
}

/* -------------------------------------------------------------------- */
/* Primitive types */

const char *prim_name(Prim p)
{
  switch (p) {
  case Prim::None:
    return "none";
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
  case Prim::Void:
    return "void";
  }
  return "unknown";
}

const char *member_kind_name(MemberKind k)
{
  switch (k) {
  case MemberKind::Primitive:
    return "primitive";
  case MemberKind::Struct:
    return "struct";
  case MemberKind::Pointer:
    return "pointer";
  case MemberKind::Opaque:
    return "opaque";
  }
  return "unknown";
}

/* Older files have different type-index orders, so primitives are recognised by name.
 * `long` follows its TLEN size. */
static Prim prim_from_name(std::string_view name, int64_t size)
{
  struct Entry {
    const char *name;
    Prim prim;
  };
  static const Entry table[] = {
      {"char", Prim::Char},
      {"uchar", Prim::U8},
      {"int8_t", Prim::I8},
      {"uint8_t", Prim::U8},
      {"short", Prim::I16},
      {"int16_t", Prim::I16},
      {"ushort", Prim::U16},
      {"uint16_t", Prim::U16},
      {"int", Prim::I32},
      {"int32_t", Prim::I32},
      {"uint", Prim::U32},
      {"uint32_t", Prim::U32},
      {"float", Prim::F32},
      {"double", Prim::F64},
      {"int64_t", Prim::I64},
      {"uint64_t", Prim::U64},
      {"bool", Prim::Bool},
      {"void", Prim::Void},
  };
  for (const Entry &e : table) {
    if (name == e.name) {
      return e.prim;
    }
  }
  if (name == "long") {
    return size == 8 ? Prim::I64 : Prim::I32;
  }
  if (name == "ulong") {
    return size == 8 ? Prim::U64 : Prim::U32;
  }
  return Prim::None;
}

/* -------------------------------------------------------------------- */
/* DNA1 parsing */

namespace {

/* A cursor over the DNA1 payload with the error reporting Sdna::parse needs. */
struct Cursor {
  const EndianReader &r;
  size_t pos = 0;
  bool ok = true;

  bool expect_tag(const char *tag)
  {
    std::span<const uint8_t> b = r.slice(pos, 4);
    if (b.size() != 4 || memcmp(b.data(), tag, 4) != 0) {
      ok = false;
      return false;
    }
    pos += 4;
    return true;
  }
  int32_t i32()
  {
    const int32_t v = r.i32(pos);
    pos += 4;
    ok = ok && !r.failed();
    return v;
  }
  int16_t i16()
  {
    const int16_t v = r.i16(pos);
    pos += 2;
    ok = ok && !r.failed();
    return v;
  }
  /* A NUL-terminated string; the view excludes the terminator. */
  std::string_view cstr()
  {
    const std::span<const uint8_t> all = r.bytes();
    size_t end = pos;
    while (end < all.size() && all[end] != 0) {
      end++;
    }
    if (end >= all.size()) {
      ok = false;
      return {};
    }
    std::string_view s(reinterpret_cast<const char *>(all.data() + pos), end - pos);
    pos = end + 1;
    return s;
  }
  void align4()
  {
    pos = (pos + 3) & ~size_t(3);
  }
};

} // namespace

std::span<const Member> Sdna::members(int struct_index) const
{
  const StructDef &s = structs_[struct_index];
  return std::span<const Member>(members_.data() + s.first_member,
                                 size_t(s.member_count));
}

int Sdna::find_struct(std::string_view name) const
{
  if (hash_collision_) {
    for (int i = 0; i < int(structs_.size()); i++) {
      if (structs_[i].name == name) {
        return i;
      }
    }
    return -1;
  }
  const int32_t *idx = const_cast<util::Map<uint64_t, int32_t> &>(struct_by_hash_)
                           .lookup_ptr(fnv1a64(name));
  if (idx && structs_[*idx].name == name) {
    return *idx;
  }
  return -1;
}

const Member *Sdna::find_member(int struct_index, std::string_view id) const
{
  for (const Member &m : members(struct_index)) {
    if (m.decl.id == id) {
      return &m;
    }
  }
  return nullptr;
}

Result<Sdna>
Sdna::parse(std::span<const uint8_t> payload, Endian endian, int pointer_size)
{
  const EndianReader r(payload, endian);
  Cursor c{r};
  Sdna sdna;
  sdna.pointer_size_ = pointer_size;

  auto fail = [&](const char *what) {
    return Status::error_at(ErrorCode::Format, int64_t(c.pos), "SDNA: %s", what);
  };

  if (!c.expect_tag("SDNA") || !c.expect_tag("NAME")) {
    return fail("missing SDNA/NAME tag");
  }
  const int32_t name_count = c.i32();
  if (!c.ok || name_count <= 0 || size_t(name_count) > payload.size()) {
    return fail("bad name count");
  }
  util::Vector<std::string_view, 4> names;
  names.ensure_capacity(size_t(name_count));
  for (int i = 0; i < name_count; i++) {
    names.append(c.cstr());
  }
  if (!c.ok) {
    return fail("truncated name table");
  }
  sdna.name_count_ = name_count;
  c.align4();

  if (!c.expect_tag("TYPE")) {
    return fail("missing TYPE tag");
  }
  const int32_t type_count = c.i32();
  if (!c.ok || type_count <= 0 || size_t(type_count) > payload.size()) {
    return fail("bad type count");
  }
  sdna.type_names_.ensure_capacity(size_t(type_count));
  for (int i = 0; i < type_count; i++) {
    sdna.type_names_.append(c.cstr());
  }
  if (!c.ok) {
    return fail("truncated type table");
  }
  c.align4();

  if (!c.expect_tag("TLEN")) {
    return fail("missing TLEN tag");
  }
  sdna.type_sizes_.ensure_capacity(size_t(type_count));
  for (int i = 0; i < type_count; i++) {
    sdna.type_sizes_.append(int64_t(uint16_t(c.i16())));
  }
  if (!c.ok) {
    return fail("truncated TLEN table");
  }
  c.align4();

  if (!c.expect_tag("STRC")) {
    return fail("missing STRC tag");
  }
  const int32_t struct_count = c.i32();
  if (!c.ok || struct_count <= 0 || size_t(struct_count) > payload.size()) {
    return fail("bad struct count");
  }

  sdna.type_prims_.ensure_capacity(size_t(type_count));
  sdna.type_struct_.ensure_capacity(size_t(type_count));
  for (int i = 0; i < type_count; i++) {
    sdna.type_prims_.append(Prim::None);
    sdna.type_struct_.append(-1);
  }

  /* First pass: struct headers, so member types can refer to any struct. */
  struct PendingMember {
    int16_t type;
    int16_t name;
  };
  util::Vector<PendingMember, 4> pending;
  sdna.structs_.ensure_capacity(size_t(struct_count));
  for (int s = 0; s < struct_count; s++) {
    StructDef def;
    def.type_index = c.i16();
    def.member_count = c.i16();
    if (!c.ok || def.type_index < 0 || def.type_index >= type_count ||
        def.member_count < 0)
    {
      return fail("bad struct header");
    }
    if (sdna.type_struct_[def.type_index] != -1) {
      return fail("two structs share a type");
    }
    def.name = sdna.type_names_[def.type_index];
    def.size = sdna.type_sizes_[def.type_index];
    def.first_member = int32_t(pending.size());
    for (int m = 0; m < def.member_count; m++) {
      PendingMember pm;
      pm.type = c.i16();
      pm.name = c.i16();
      if (!c.ok || pm.type < 0 || pm.type >= type_count || pm.name < 0 ||
          pm.name >= name_count)
      {
        return fail("bad struct member");
      }
      pending.append(pm);
    }
    sdna.type_struct_[def.type_index] = s;
    sdna.structs_.append(def);
  }

  for (int t = 0; t < type_count; t++) {
    if (sdna.type_struct_[t] == -1) {
      sdna.type_prims_[t] = prim_from_name(sdna.type_names_[t], sdna.type_sizes_[t]);
    }
  }

  /* Second pass: member layouts. */
  sdna.members_.ensure_capacity(size_t(pending.size()));
  for (StructDef &def : sdna.structs_) {
    int64_t offset = 0;
    for (int m = 0; m < def.member_count; m++) {
      const PendingMember &pm = pending[def.first_member + m];
      Member mem;
      if (!parse_member_decl(names[pm.name], mem.decl)) {
        return Status::error(ErrorCode::Format,
                             "SDNA: cannot parse member name '%.*s' in struct %.*s",
                             int(names[pm.name].size()),
                             names[pm.name].data(),
                             int(def.name.size()),
                             def.name.data());
      }
      mem.type_index = pm.type;
      mem.offset = offset;
      if (mem.decl.is_pointer()) {
        mem.kind = MemberKind::Pointer;
        mem.elem_size = pointer_size;
      } else if (sdna.type_struct_[pm.type] != -1) {
        mem.kind = MemberKind::Struct;
        mem.struct_index = sdna.type_struct_[pm.type];
        mem.elem_size = sdna.type_sizes_[pm.type];
      } else if (sdna.type_prims_[pm.type] != Prim::None) {
        mem.kind = MemberKind::Primitive;
        mem.prim = sdna.type_prims_[pm.type];
        mem.elem_size = sdna.type_sizes_[pm.type];
      } else {
        mem.kind = MemberKind::Opaque;
        mem.elem_size = sdna.type_sizes_[pm.type];
      }
      if (mem.kind != MemberKind::Pointer && sdna.type_struct_[pm.type] == -1) {
        mem.prim = sdna.type_prims_[pm.type];
      }
      mem.size = mem.elem_size * mem.decl.array_len();
      offset += mem.size;
      sdna.members_.append(mem);
    }
    def.computed_size = offset;
    if (def.computed_size != def.size) {
      sdna.size_mismatches_++;
    }
  }

  for (int s = 0; s < struct_count; s++) {
    const uint64_t h = fnv1a64(sdna.structs_[s].name);
    if (!sdna.struct_by_hash_.add(h, s)) {
      sdna.hash_collision_ = true;
    }
  }
  return sdna;
}

} // namespace bx
