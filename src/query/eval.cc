#include "query/eval.h"

#include "blend/libraries.h"
#include "blend/links.h"
#include "format/aliases.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace bx::query {

namespace {

std::string_view block_code_text(const BlockInfo &b)
{
  size_t n = 0;
  while (n < 4 && b.code.c[n]) {
    n++;
  }
  return std::string_view(b.code.c, n);
}

Item make_int(int64_t v)
{
  Item it;
  it.kind = Item::Kind::Int;
  it.i = v;
  return it;
}

Item make_string(std::string_view s)
{
  Item it;
  it.kind = Item::Kind::String;
  it.str = s;
  return it;
}

/* A comparable value extracted from an item. Integers stay integers, so 64-bit
 * addresses compare exactly. */
struct Value {
  enum class Kind : uint8_t { Null, Num, Str, Other };
  Kind kind = Kind::Other;
  bool is_int = false;
  int64_t i = 0;
  double num = 0;
  std::string_view str;
};

bool prim_is_int(Prim p)
{
  return p != Prim::F32 && p != Prim::F64 && p != Prim::None && p != Prim::Void;
}

bool parse_hex(std::string_view s, int64_t &out)
{
  if (s.size() < 3 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) {
    return false;
  }
  uint64_t v = 0;
  for (size_t k = 2; k < s.size(); k++) {
    const char h = s[k];
    if (h >= '0' && h <= '9') {
      v = v * 16 + uint64_t(h - '0');
    } else if ((h | 0x20) >= 'a' && (h | 0x20) <= 'f') {
      v = v * 16 + uint64_t((h | 0x20) - 'a' + 10);
    } else {
      return false;
    }
  }
  out = int64_t(v);
  return true;
}

template <typename T> bool order(CmpOp op, T a, T b)
{
  switch (op) {
  case CmpOp::Eq:
    return a == b;
  case CmpOp::Ne:
    return a != b;
  case CmpOp::Lt:
    return a < b;
  case CmpOp::Le:
    return a <= b;
  case CmpOp::Gt:
    return a > b;
  case CmpOp::Ge:
    return a >= b;
  case CmpOp::Contains:
    return false;
  }
  return false;
}

Value value_of(const Item &it)
{
  Value v;
  switch (it.kind) {
  case Item::Kind::Field: {
    const FieldView &f = it.f;
    if (f.is_string()) {
      v.kind = Value::Kind::Str;
      v.str = f.as_string();
    } else if (!f.is_array() && f.kind() == MemberKind::Primitive) {
      v.kind = Value::Kind::Num;
      v.num = f.as_double();
      v.is_int = prim_is_int(f.member().prim);
      v.i = f.member().prim == Prim::U64 ? int64_t(f.as_uint()) : f.as_int();
    }
    return v;
  }
  case Item::Kind::String:
    v.kind = Value::Kind::Str;
    v.str = it.str;
    return v;
  case Item::Kind::Int:
  case Item::Kind::Bool:
    v.kind = Value::Kind::Num;
    v.num = double(it.i);
    v.is_int = true;
    v.i = it.i;
    return v;
  case Item::Kind::Float:
    v.kind = Value::Kind::Num;
    v.num = it.d;
    return v;
  case Item::Kind::Null:
    v.kind = Value::Kind::Null;
    return v;
  case Item::Kind::Target:
    v.kind = it.t.shape == Target::Shape::Null ? Value::Kind::Null : Value::Kind::Other;
    return v;
  default:
    return v;
  }
}

bool compare(const Value &v, CmpOp op, const Literal &lit, std::string_view lit_str)
{
  if (lit.kind == Literal::Kind::Null) {
    const bool is_null = v.kind == Value::Kind::Null;
    return op == CmpOp::Eq ? is_null : op == CmpOp::Ne ? !is_null : false;
  }
  int64_t hex = 0;
  if (lit.kind == Literal::Kind::String && !(v.is_int && parse_hex(lit_str, hex))) {
    if (v.kind != Value::Kind::Str) {
      return op == CmpOp::Ne;
    }
    if (op == CmpOp::Contains) {
      return v.str.find(lit_str) != std::string_view::npos;
    }
    return order(op, v.str.compare(lit_str), 0);
  }
  if (v.kind != Value::Kind::Num) {
    return op == CmpOp::Ne;
  }
  if (lit.kind == Literal::Kind::String) {
    return order(op, v.i, hex); /* "0x1a2b" against an integer */
  }
  if (v.is_int && lit.kind != Literal::Kind::Float) {
    return order(op, v.i, lit.kind == Literal::Kind::Bool ? int64_t(lit.b) : lit.i);
  }
  return order(op, v.num, lit.f);
}

const char *kind_desc(const Item &it)
{
  switch (it.kind) {
  case Item::Kind::Struct:
    return "a struct";
  case Item::Kind::Field:
    return it.f.is_string() ? "a string" : it.f.is_array() ? "an array" : "a value";
  case Item::Kind::Target:
    return it.t.shape == Target::Shape::Bytes      ? "raw bytes (use '| as(Struct)')"
           : it.t.shape == Target::Shape::Dangling ? "a dangling pointer"
                                                   : "an array";
  case Item::Kind::List:
    return "a list";
  case Item::Kind::PrimElem:
  case Item::Kind::Int:
  case Item::Kind::Float:
  case Item::Kind::Bool:
    return "a number";
  case Item::Kind::String:
    return "a string";
  case Item::Kind::Null:
    return "null";
  case Item::Kind::Block:
    return "a block";
  case Item::Kind::DnaStruct:
    return "a DNA struct";
  case Item::Kind::Schema:
    return "a schema";
  case Item::Kind::Keys:
    return "a key list";
  case Item::Kind::Raw:
    return "raw bytes";
  case Item::Kind::File:
    return "the file summary";
  case Item::Kind::Export:
    return "an exported ID";
  case Item::Kind::Library:
    return "a library";
  }
  return "a value";
}

} // namespace

Status Evaluator::error(int col, const char *fmt, ...) const
{
  char buf[1024];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  return Status::error(ErrorCode::Query, "column %d: %s", col, buf);
}

bool Evaluator::is_id_root(const StructView &s) const
{
  if (!s.valid() || s.owner() < 0) {
    return false;
  }
  const BlendFile &f = s.file();
  const BlockInfo &b = f.blocks()[s.owner()];
  return b.code.is_id() && size_t(b.offset) == s.offset() &&
         f.is_id_struct(s.struct_index());
}

std::string_view Evaluator::id_display_name(const BlendFile &f, int32_t block) const
{
  const std::string_view name = f.id_name(f.blocks()[block]);
  return name.size() >= 2 ? name.substr(2) : name;
}

const BlendFile &Evaluator::file_of(const Item &it) const
{
  switch (it.kind) {
  case Item::Kind::Struct:
  case Item::Kind::List:
  case Item::Kind::Keys:
    return it.s.valid() ? it.s.file() : file_;
  case Item::Kind::Field:
    return it.f.file();
  case Item::Kind::Target:
    return it.t.file ? *it.t.file : file_;
  default:
    return it.file ? *it.file : file_;
  }
}

Item Evaluator::follow(Item it) const
{
  if (!is_placeholder(it)) {
    return it;
  }
  Libraries *libs = it.s.file().libraries();
  if (!libs || !libs->following()) {
    return it;
  }
  const Followed fw = libs->follow(it.s.file(), it.s.owner());
  if (fw.result == Followed::Result::Found) {
    const StructView v = id_view(*fw.file, fw.block);
    if (v.valid()) {
      it.s = v;
    }
  }
  return it;
}

Item Evaluator::normalize(Item it) const
{
  if (it.kind == Item::Kind::Field) {
    const FieldView &f = it.f;
    if (f.is_array() || f.is_string()) {
      return it;
    }
    if (f.kind() == MemberKind::Pointer && !f.is_function_pointer()) {
      Item t;
      t.kind = Item::Kind::Target;
      t.t = f.deref();
      return normalize(t);
    }
    if (f.kind() == MemberKind::Struct) {
      Item s;
      s.s = f.as_struct();
      s.kind = is_listbase(f.file(), f.member().struct_index) ? Item::Kind::List
                                                              : Item::Kind::Struct;
      return s;
    }
    return it;
  }
  if (it.kind == Item::Kind::Target) {
    const Target &t = it.t;
    if (t.shape == Target::Shape::Null) {
      Item n;
      n.kind = Item::Kind::Null;
      return n;
    }
    if (t.shape == Target::Shape::Structs && t.count == 1) {
      Item s;
      s.kind = Item::Kind::Struct;
      s.s = target_struct(*t.file, t, 0);
      return follow(s);
    }
    if (t.shape == Target::Shape::Prims && t.prim == Prim::Char && t.components == 1) {
      std::span<const uint8_t> raw = t.file->reader().slice(t.offset, size_t(t.count));
      size_t n = 0;
      while (n < raw.size() && raw[n] != 0) {
        n++;
      }
      return make_string(std::string_view(reinterpret_cast<const char *>(raw.data()), n));
    }
  }
  return it;
}

bool Evaluator::is_array_like(const Item &it) const
{
  switch (it.kind) {
  case Item::Kind::Field:
    return it.f.is_array() && !it.f.is_string();
  case Item::Kind::Target:
    return it.t.shape == Target::Shape::Structs || it.t.shape == Target::Shape::Prims ||
           it.t.shape == Target::Shape::Pointers;
  case Item::Kind::List:
    return true;
  default:
    return false;
  }
}

int64_t Evaluator::element_count(const Item &it) const
{
  switch (it.kind) {
  case Item::Kind::Field:
    return it.f.count();
  case Item::Kind::Target:
    return it.t.count;
  case Item::Kind::List: {
    int64_t n = 0;
    ListIter li(it.s.file(), it.s);
    while (li.next().valid()) {
      n++;
    }
    return n;
  }
  default:
    return 0;
  }
}

Item Evaluator::element_at(const Item &it, int64_t i) const
{
  Item e;
  if (it.kind == Item::Kind::Field) {
    e.kind = Item::Kind::Field;
    e.f = it.f.element(i);
    return normalize(e);
  }
  if (it.kind == Item::Kind::Target) {
    const Target &t = it.t;
    switch (t.shape) {
    case Target::Shape::Structs:
      e.kind = Item::Kind::Struct;
      e.s = target_struct(*t.file, t, i);
      return follow(e);
    case Target::Shape::Prims: {
      static const int sizes[] = {0, 1, 1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 1, 0};
      e.kind = Item::Kind::PrimElem;
      e.file = t.file;
      e.prim = t.prim;
      e.comps = t.components;
      e.offset = t.offset + size_t(i * sizes[int(t.prim)] * t.components);
      return e;
    }
    case Target::Shape::Pointers: {
      const BlendFile &tf = *t.file;
      const int psize = tf.header().pointer_size;
      const uint64_t old = tf.reader().pointer(t.offset + size_t(i * psize), psize);
      e.kind = Item::Kind::Target;
      e.t = resolve_target(tf, old, t.owner, t.element_struct, Prim::None, 1, 1);
      return normalize(e);
    }
    default:
      return e;
    }
  }
  if (it.kind == Item::Kind::List) {
    ListIter li(it.s.file(), it.s);
    StructView v = li.next();
    for (int64_t k = 0; k < i && v.valid(); k++) {
      v = li.next();
    }
    if (v.valid()) {
      e.kind = Item::Kind::Struct;
      e.s = v;
    }
  }
  return e;
}

void Evaluator::elements(const Item &it, ItemList &out) const
{
  if (it.kind == Item::Kind::List) {
    ListIter li(it.s.file(), it.s);
    for (StructView v = li.next(); v.valid(); v = li.next()) {
      Item e;
      e.kind = Item::Kind::Struct;
      e.s = v;
      out.append(e);
    }
    return;
  }
  const int64_t n = element_count(it);
  for (int64_t i = 0; i < n; i++) {
    out.append(element_at(it, i));
  }
}

bool Evaluator::element_name(const Item &it, std::string_view &out) const
{
  if (it.kind == Item::Kind::Struct) {
    if (is_id_root(it.s)) {
      out = id_display_name(it.s.file(), it.s.owner());
      return true;
    }
    if (std::optional<FieldView> f = find_field(it.s, "name")) {
      Item n;
      n.kind = Item::Kind::Field;
      n.f = *f;
      n = normalize(n);
      if (n.kind == Item::Kind::String) {
        out = n.str;
        return true;
      }
      if (n.kind == Item::Kind::Field && n.f.is_string()) {
        out = n.f.as_string();
        return true;
      }
    }
    return false;
  }
  if (it.kind == Item::Kind::DnaStruct) {
    out = file_.sdna().struct_at(it.index).name;
    return true;
  }
  return false;
}

Status Evaluator::source(Stream &out)
{
  const Source &src = q_.source;
  ItemList all;
  switch (src.kind) {
  case Source::Kind::File: {
    Item f;
    f.kind = Item::Kind::File;
    out.items.append(f);
    out.plural = false;
    return Status::ok();
  }
  case Source::Kind::Libraries:
  case Source::Kind::Linked: {
    Libraries *libs = file_.libraries();
    if (!libs) {
      return error(src.col, "this file was opened without its libraries");
    }
    if (src.kind == Source::Kind::Linked) {
      LinkClosure closure;
      collect_linked(*libs, closure);
      for (const LinkedId &id : closure.ids) {
        Item it;
        it.kind = Item::Kind::Struct;
        it.s = id_view(*libs->entry(id.entry).file, id.block);
        if (it.s.valid()) {
          all.append(it);
        }
      }
      break;
    }
    util::Vector<int, 8> entries;
    reported_libraries(*libs, entries);
    for (int e : entries) {
      Item it;
      it.kind = Item::Kind::Library;
      it.index = e;
      all.append(it);
    }
    break;
  }
  case Source::Kind::Dna: {
    if (src.has_dna_struct) {
      const int s = find_struct_any(file_.sdna(), q_.str(src.dna_struct));
      if (s == -1) {
        return error(src.col,
                     "this file's DNA has no struct named '%.*s'",
                     int(src.dna_struct.len),
                     q_.str(src.dna_struct).data());
      }
      Item it;
      it.kind = Item::Kind::Schema;
      it.index = s;
      out.items.append(it);
      out.plural = false;
      return Status::ok();
    }
    for (int s = 0; s < file_.sdna().struct_count(); s++) {
      Item it;
      it.kind = Item::Kind::DnaStruct;
      it.index = s;
      all.append(it);
    }
    break;
  }
  case Source::Kind::Blocks:
    for (int32_t b = 0; b < int32_t(file_.blocks().size()); b++) {
      Item it;
      it.kind = Item::Kind::Block;
      it.index = b;
      all.append(it);
    }
    break;
  case Source::Kind::Ids:
    for (int32_t b : file_.id_blocks()) {
      if (file_.id_code(file_.blocks()[b]) == src.code) {
        Item it;
        it.kind = Item::Kind::Struct;
        it.s = id_view(file_, b);
        if (it.s.valid()) {
          all.append(it);
        }
      }
    }
    break;
  }

  if (!src.has_sel) {
    out.items = std::move(all);
    for (Item &it : out.items) {
      it = follow(it);
    }
    out.plural = true;
    return Status::ok();
  }
  const Selector::Kind k = src.sel.kind;
  out.plural = !(k == Selector::Kind::Index || k == Selector::Kind::Name ||
                 k == Selector::Kind::Lib);
  if (Status st = select_from(all, src.sel, true, out.items); !st.is_ok()) {
    return st;
  }
  for (Item &it : out.items) {
    it = follow(it); /* after selecting, so names and `lib:` see the placeholders */
  }
  if (out.items.size() == 0 && (k == Selector::Kind::Name || k == Selector::Kind::Lib)) {
    return source_miss(all);
  }
  return Status::ok();
}

Status Evaluator::source_miss(const ItemList &all) const
{
  const Source &src = q_.source;
  const Selector &sel = src.sel;
  const bool by_name = sel.kind == Selector::Kind::Name;
  const std::string_view want = q_.str(by_name ? sel.s1 : sel.s2);
  const std::string_view type =
      src.kind == Source::Kind::Ids ? q_.str(src.type_name) : std::string_view("struct");

  /* A bare name only matches local IDs; say so when a linked one exists. */
  for (const Item &it : all) {
    if (by_name && it.kind == Item::Kind::Struct) {
      const BlendFile &f = it.s.file();
      const BlockInfo &b = f.blocks()[it.s.owner()];
      if (b.library >= 0 && id_display_name(f, it.s.owner()) == want) {
        const std::string_view lib = f.library_path(f.blocks()[b.library]);
        return error(
            sel.col,
            "no local %.*s named '%.*s', but a linked one exists; select it with "
            "%.*s[lib:'%.*s':'%.*s']",
            int(type.size()),
            type.data(),
            int(want.size()),
            want.data(),
            int(type.size()),
            type.data(),
            int(lib.size()),
            lib.data(),
            int(want.size()),
            want.data());
      }
    }
  }
  char names[600];
  int len = 0;
  int listed = 0;
  for (const Item &it : all) {
    std::string_view n;
    const bool local =
        it.kind != Item::Kind::Struct || it.s.file().blocks()[it.s.owner()].library < 0;
    if (listed >= 20 || !element_name(it, n) || local != by_name) {
      continue;
    }
    const int w = snprintf(names + len,
                           sizeof(names) - size_t(len),
                           "%s\"%.*s\"",
                           listed ? ", " : "",
                           int(n.size()),
                           n.data());
    if (w < 0 || len + w >= int(sizeof(names)) - 1) {
      break;
    }
    len += w;
    listed++;
  }
  names[len] = 0;
  return error(sel.col,
               "no %s%.*s named '%.*s'%s%s",
               by_name && src.kind == Source::Kind::Ids ? "local " : "",
               int(type.size()),
               type.data(),
               int(want.size()),
               want.data(),
               listed ? "; candidates: " : "",
               names);
}

std::optional<FieldView> Evaluator::find_field(const StructView &s,
                                               std::string_view name) const
{
  /* The struct, then its leading base struct (`ID id`, `ModifierData modifier`): DNA
   * structs extend one another by embedding the base as the first member. */
  StructView cur = s;
  for (int depth = 0; depth < 4 && cur.valid(); depth++) {
    if (std::optional<FieldView> f = cur.field(name)) {
      return f;
    }
    std::span<const Member> ms = cur.members();
    if (ms.empty() || ms[0].kind != MemberKind::Struct || ms[0].decl.ndims != 0 ||
        is_listbase(cur.file(), ms[0].struct_index))
    {
      break;
    }
    cur = cur.field_at(ms[0]).as_struct();
  }
  return std::nullopt;
}

Status Evaluator::member(const Item &it,
                         std::string_view name,
                         int col,
                         ItemList &out,
                         bool &plural,
                         bool *found)
{
  auto hit = [&](const Item &v) {
    out.append(v);
    if (found) {
      *found = true;
    }
    return Status::ok();
  };
  switch (it.kind) {
  case Item::Kind::Struct: {
    if (name == "name" && is_id_root(it.s)) {
      return hit(make_string(id_display_name(it.s.file(), it.s.owner())));
    }
    if (name == "data" && it.s.type_name() == "CustomDataLayer") {
      Item t;
      t.kind = Item::Kind::Target;
      t.t = cd_layer_data(it.s.file(), it.s);
      return hit(normalize(t));
    }
    if (std::optional<FieldView> f = find_field(it.s, name)) {
      Item fi;
      fi.kind = Item::Kind::Field;
      fi.f = *f;
      return hit(normalize(fi));
    }
    if (found) {
      return Status::ok();
    }
    char names[700];
    int len = 0;
    for (const Member &m : it.s.members()) {
      const int w = snprintf(names + len,
                             sizeof(names) - size_t(len),
                             "%s%.*s",
                             len ? ", " : "",
                             int(m.decl.id.size()),
                             m.decl.id.data());
      if (w < 0 || len + w >= int(sizeof(names)) - 6) {
        memcpy(names + len, ", ...", 6);
        len += 5;
        break;
      }
      len += w;
    }
    names[len] = 0;
    return error(col,
                 "%.*s has no member '%.*s'; its members are: %s",
                 int(it.s.type_name().size()),
                 it.s.type_name().data(),
                 int(name.size()),
                 name.data(),
                 names);
  }
  case Item::Kind::Null:
    return hit(it);
  case Item::Kind::Library: {
    Item v;
    if (Status st = library_member(it, name, col, v); !st.is_ok()) {
      return found ? Status::ok() : st;
    }
    return hit(v);
  }
  case Item::Kind::Block: {
    const BlockInfo &b = file_.blocks()[it.index];
    if (name == "index") {
      return hit(make_int(it.index));
    }
    if (name == "code") {
      return hit(make_string(block_code_text(b)));
    }
    if (name == "struct") {
      return hit(make_string(file_.block_struct_name(b)));
    }
    if (name == "count") {
      return hit(make_int(b.count));
    }
    if (name == "length") {
      return hit(make_int(b.length));
    }
    if (name == "old") {
      Item o = make_int(int64_t(b.old));
      o.hex = true;
      return hit(o);
    }
    if (name == "owner") {
      return hit(make_int(b.owner));
    }
    if (found) {
      return Status::ok();
    }
    return error(
        col,
        "a block has no field '%.*s'; its fields are: index, code, struct, count, "
        "length, old, owner",
        int(name.size()),
        name.data());
  }
  case Item::Kind::DnaStruct: {
    const StructDef &def = file_.sdna().struct_at(it.index);
    if (name == "name") {
      return hit(make_string(def.name));
    }
    if (name == "size") {
      return hit(make_int(def.size));
    }
    if (name == "members") {
      return hit(make_int(def.member_count));
    }
    if (found) {
      return Status::ok();
    }
    return error(col,
                 "a DNA struct has no field '%.*s'; its fields are: name, size, members",
                 int(name.size()),
                 name.data());
  }
  default:
    break;
  }
  if (it.kind == Item::Kind::Target && it.t.shape == Target::Shape::Dangling) {
    Item n;
    n.kind = Item::Kind::Null;
    return hit(n);
  }
  if (is_array_like(it)) {
    plural = true;
    ItemList elems;
    elements(it, elems);
    bool any = false;
    for (const Item &e : elems) {
      if (Status st = member(e, name, col, out, plural, &any); !st.is_ok()) {
        return st;
      }
    }
    if (any && found) {
      *found = true;
    }
    if (!any && !found && elems.size() > 0) {
      return member(elems[0], name, col, out, plural, nullptr);
    }
    return Status::ok();
  }
  return error(
      col, "cannot take '.%.*s' of %s", int(name.size()), name.data(), kind_desc(it));
}

Status Evaluator::select(const Item &it, const Selector &sel, ItemList &out, bool &plural)
{
  if (sel.kind != Selector::Kind::Index) {
    plural = true;
  }
  if (sel.kind == Selector::Kind::Lib) {
    return error(sel.col,
                 "'lib:' selects linked IDs and only works right after the ID type");
  }
  if (it.kind == Item::Kind::Null ||
      (it.kind == Item::Kind::Target && it.t.shape == Target::Shape::Dangling))
  {
    return Status::ok();
  }
  if (it.kind == Item::Kind::Struct) {
    /* A struct selects like a one-element array, so `layers[*]` and `layers[0]` work
     * whether a pointer leads to one struct or to several. */
    ItemList one;
    one.append(it);
    return select_from(one, sel, false, out);
  }
  if (!is_array_like(it)) {
    return error(sel.col, "cannot index %s", kind_desc(it));
  }
  /* Index and slice address elements directly; the rest visit every element. */
  if (sel.kind == Selector::Kind::Index || sel.kind == Selector::Kind::Slice) {
    if (it.kind == Item::Kind::List) {
      ItemList elems;
      elements(it, elems);
      return select_from(elems, sel, false, out);
    }
    const int64_t n = element_count(it);
    int64_t a = sel.has_a ? sel.a : 0;
    int64_t b = sel.kind == Selector::Kind::Index ? a + 1 : (sel.has_b ? sel.b : n);
    if (sel.kind == Selector::Kind::Index && a < 0) {
      a += n;
      b = a + 1;
    } else if (sel.kind == Selector::Kind::Slice) {
      a = a < 0 ? a + n : a;
      b = b < 0 ? b + n : b;
    }
    a = a < 0 ? 0 : a;
    b = b > n ? n : b;
    for (int64_t i = a; i < b; i++) {
      out.append(element_at(it, i));
    }
    return Status::ok();
  }
  ItemList elems;
  elements(it, elems);
  return select_from(elems, sel, false, out);
}

Status Evaluator::select_from(const ItemList &elems,
                              const Selector &sel,
                              bool source,
                              ItemList &out)
{
  const int64_t n = int64_t(elems.size());
  switch (sel.kind) {
  case Selector::Kind::All:
    for (const Item &e : elems) {
      out.append(e);
    }
    return Status::ok();
  case Selector::Kind::Index:
  case Selector::Kind::Slice: {
    int64_t a = sel.has_a ? sel.a : 0;
    int64_t b = sel.has_b ? sel.b : n;
    if (sel.kind == Selector::Kind::Index) {
      a = a < 0 ? a + n : a;
      b = a + 1;
    } else {
      a = a < 0 ? a + n : a;
      b = b < 0 ? b + n : b;
    }
    a = a < 0 ? 0 : a;
    b = b > n ? n : b;
    for (int64_t i = a; i < b; i++) {
      out.append(elems[i]);
    }
    return Status::ok();
  }
  case Selector::Kind::Name: {
    const std::string_view want = q_.str(sel.s1);
    for (const Item &e : elems) {
      if (source && e.kind == Item::Kind::Struct &&
          e.s.file().blocks()[e.s.owner()].library >= 0)
      {
        continue; /* a bare name means a local ID */
      }
      std::string_view name;
      if (element_name(e, name) && (name == want || (e.kind == Item::Kind::DnaStruct &&
                                                     current_struct_name(name) == want)))
      {
        out.append(e);
      }
    }
    return Status::ok();
  }
  case Selector::Kind::Lib: {
    if (!source || q_.source.kind != Source::Kind::Ids) {
      return error(sel.col,
                   "'lib:' selects linked IDs and only works right after the ID type");
    }
    const std::string_view lib = q_.str(sel.s1);
    const std::string_view want = q_.str(sel.s2);
    for (const Item &e : elems) {
      const BlockInfo &b = file_.blocks()[e.s.owner()];
      if (b.library < 0 || id_display_name(file_, e.s.owner()) != want) {
        continue;
      }
      /* The path as stored, or its file name. */
      const std::string_view path = file_.library_path(file_.blocks()[b.library]);
      const size_t cut = path.find_last_of("/\\");
      const std::string_view base =
          cut == std::string_view::npos ? path : path.substr(cut + 1);
      if (path == lib || base == lib) {
        out.append(e);
      }
    }
    return Status::ok();
  }
  case Selector::Kind::Pred: {
    bool any_found = false;
    for (const Item &e : elems) {
      bool result = false;
      bool found = true;
      if (Status st = test(sel.pred, e, result, found); !st.is_ok()) {
        return st;
      }
      any_found |= found;
      if (result) {
        out.append(e);
      }
    }
    if (!any_found) {
      /* No element had a member the condition names: report it, it is likely a typo.
       * Link placeholders hold no data, so they never count. */
      for (const Item &e : elems) {
        if (!is_placeholder(e)) {
          return test_strict(sel.pred, e);
        }
      }
    }
    return Status::ok();
  }
  }
  return Status::ok();
}

Status Evaluator::path_values(
    const PredNode &n, const Item &elem, ItemList &out, bool &found, bool strict)
{
  ItemList cur;
  cur.append(elem);
  for (int k = 0; k < n.path_count; k++) {
    const PathSeg &seg = q_.path[n.path_first + k];
    ItemList next;
    bool plural = false;
    bool any = false;
    for (const Item &c : cur) {
      if (Status st =
              member(c, q_.str(seg.name), n.col, next, plural, strict ? nullptr : &any);
          !st.is_ok())
      {
        return st;
      }
    }
    if (!strict && !any && cur.size() > 0) {
      found = false;
      return Status::ok();
    }
    if (seg.has_index) {
      Selector sel;
      sel.kind = Selector::Kind::Index;
      sel.a = seg.index;
      sel.has_a = true;
      sel.col = n.col;
      ItemList indexed;
      for (const Item &c : next) {
        if (Status st = select(c, sel, indexed, plural); !st.is_ok()) {
          return st;
        }
      }
      next = std::move(indexed);
    }
    cur = std::move(next);
  }
  out = std::move(cur);
  return Status::ok();
}

Status Evaluator::test(int pred, const Item &elem, bool &result, bool &found)
{
  const PredNode &n = q_.preds[pred];
  switch (n.kind) {
  case PredNode::Kind::Or:
  case PredNode::Kind::And: {
    bool a = false, b = false;
    if (Status st = test(n.a, elem, a, found); !st.is_ok()) {
      return st;
    }
    if (Status st = test(n.b, elem, b, found); !st.is_ok()) {
      return st;
    }
    result = n.kind == PredNode::Kind::Or ? (a || b) : (a && b);
    return Status::ok();
  }
  case PredNode::Kind::Not: {
    bool a = false;
    if (Status st = test(n.a, elem, a, found); !st.is_ok()) {
      return st;
    }
    result = !a;
    return Status::ok();
  }
  case PredNode::Kind::Cmp: {
    ItemList values;
    bool here = true;
    if (Status st = path_values(n, elem, values, here, false); !st.is_ok()) {
      return st;
    }
    found = found && here;
    result = false;
    if (!here) {
      return Status::ok(); /* a missing member never matches, not even `== null` */
    }
    if (values.size() == 0) {
      Item null_item;
      values.append(null_item); /* through a null pointer */
    }
    /* Through an array, the condition holds if it holds for any value. */
    for (const Item &v : values) {
      Value val = value_of(v);
      if (v.kind == Item::Kind::PrimElem && v.comps == 1) {
        val.kind = Value::Kind::Num;
        val.is_int = prim_is_int(v.prim);
        val.num = read_prim_double(v);
        val.i = int64_t(val.num);
      }
      if (compare(val, n.op, n.lit, q_.str(n.lit.s))) {
        result = true;
        break;
      }
    }
    return Status::ok();
  }
  }
  return Status::ok();
}

Status Evaluator::test_strict(int pred, const Item &elem)
{
  const PredNode &n = q_.preds[pred];
  if (n.kind == PredNode::Kind::Cmp) {
    ItemList v;
    bool found = true;
    return path_values(n, elem, v, found, true);
  }
  if (Status st = test_strict(n.a, elem); !st.is_ok()) {
    return st;
  }
  return n.b >= 0 ? test_strict(n.b, elem) : Status::ok();
}

double Evaluator::read_prim_double(const Item &it) const
{
  const EndianReader &r = file_of(it).reader();
  switch (it.prim) {
  case Prim::Char:
  case Prim::I8:
    return int8_t(r.u8(it.offset));
  case Prim::U8:
  case Prim::Bool:
    return r.u8(it.offset);
  case Prim::I16:
    return r.i16(it.offset);
  case Prim::U16:
    return r.u16(it.offset);
  case Prim::I32:
    return r.i32(it.offset);
  case Prim::U32:
    return r.u32(it.offset);
  case Prim::I64:
    return double(r.i64(it.offset));
  case Prim::U64:
    return double(r.u64(it.offset));
  case Prim::F32:
    return r.f32(it.offset);
  case Prim::F64:
    return r.f64(it.offset);
  default:
    return 0;
  }
}

bool Evaluator::is_placeholder(const Item &it) const
{
  return it.kind == Item::Kind::Struct && is_id_root(it.s) &&
         it.s.file().blocks()[it.s.owner()].library >= 0 && it.s.type_name() == "ID";
}

Status
Evaluator::library_member(const Item &it, std::string_view name, int col, Item &out) const
{
  const Libraries &libs = *file_.libraries();
  const LibraryEntry &e = libs.entry(it.index);
  if (name == "path") {
    out = make_string(libs.label(it.index));
  } else if (name == "resolved") {
    out = make_string(std::string_view(e.key.c_str(), e.key.size()));
  } else if (name == "status") {
    out = make_string(library_state_name(e.state));
  } else if (name == "message") {
    out = make_string(std::string_view(e.message.c_str(), e.message.size()));
  } else {
    return error(col,
                 "a library has no field '%.*s'; its fields are: path, resolved, status, "
                 "message",
                 int(name.size()),
                 name.data());
  }
  return Status::ok();
}

Status Evaluator::step(const Step &st, Stream &io)
{
  ItemList out;
  bool any = false;
  for (const Item &it : io.items) {
    Status s = st.kind == Step::Kind::Member
                   ? member(it, q_.str(st.name), st.col, out, io.plural, &any)
                   : select(it, st.sel, out, io.plural);
    if (!s.is_ok()) {
      return s;
    }
  }
  /* Items lacking the member are dropped (objects of other types, say); if none has it,
   * it is most likely a typo, and the error lists the members that do exist. */
  if (st.kind == Step::Kind::Member && !any) {
    for (const Item &it : io.items) {
      if (!is_placeholder(it)) {
        ItemList ignored;
        return member(it, q_.str(st.name), st.col, ignored, io.plural, nullptr);
      }
    }
  }
  io.items = std::move(out);
  return Status::ok();
}

Status Evaluator::run(Stream &out)
{
  if (Status st = source(out); !st.is_ok()) {
    return st;
  }
  for (const Step &s : q_.steps) {
    if (Status st = step(s, out); !st.is_ok()) {
      return st;
    }
  }
  return functions(out);
}

} // namespace bx::query
