#include "export/material/decls.h"

#include "base/status.h"

#include "litestl/util/vector.h"

#include <cmath>
#include <initializer_list>

namespace bx::material {

namespace {

DeclValue v_floats(std::initializer_list<float> v)
{
  DeclValue d;
  d.n = 0;
  for (float x : v) {
    if (d.n < 4) {
      d.v[d.n++] = x;
    }
  }
  d.kind = d.n == 1 ? DeclValue::Kind::Float : DeclValue::Kind::Floats;
  return d;
}

DeclValue v_int(int64_t i)
{
  DeclValue d;
  d.kind = DeclValue::Kind::Int;
  d.i = i;
  return d;
}

DeclValue v_bool(int b)
{
  DeclValue d;
  d.kind = DeclValue::Kind::Bool;
  d.i = b;
  return d;
}

DeclValue v_str(const char *s)
{
  DeclValue d;
  d.kind = DeclValue::Kind::String;
  d.s = s;
  return d;
}

enum class Tag : uint8_t { Node, Inputs, Outputs, Settings, Socket, Setting, End };

/* The table as one flat list, split into nodes on first use. */
struct Entry {
  const char *a;
  const char *b;
  const char *c;
  DeclValue value;
  Tag tag = Tag::Socket;
};

#define BX_VAL(...) v_floats({__VA_ARGS__})
#define BX_INT(x) v_int(x)
#define BX_BOOL(x) v_bool(x)
#define BX_STR(x) v_str(x)
#define BX_NONE DeclValue()
#define BX_NODE_BEGIN(idname, width, name)                                               \
  {idname, name, nullptr, v_floats({width}), Tag::Node},
#define BX_INPUTS {nullptr, nullptr, nullptr, DeclValue(), Tag::Inputs},
#define BX_OUTPUTS {nullptr, nullptr, nullptr, DeclValue(), Tag::Outputs},
#define BX_SETTINGS {nullptr, nullptr, nullptr, DeclValue(), Tag::Settings},
#define BX_PROP(name, value) {name, nullptr, nullptr, value, Tag::Setting},
#define BX_NODE_END {nullptr, nullptr, nullptr, DeclValue(), Tag::End},

const Entry ENTRIES[] = {
#include "export/material/node_decls.inc"
};

#undef BX_NODE_BEGIN
#undef BX_INPUTS
#undef BX_OUTPUTS
#undef BX_SETTINGS
#undef BX_PROP
#undef BX_NODE_END

struct EnumEntry {
  int64_t value;
  const char *word;
  const char *owner = nullptr; ///< set on the entry that starts a table
  const char *prop = nullptr;
};

#define BX_ENUM_BEGIN(owner, prop) {0, nullptr, owner, prop},
#define BX_ENUM_END

const EnumEntry ENUMS[] = {
#include "export/material/node_decls.inc"
};

#undef BX_ENUM_BEGIN
#undef BX_ENUM_END
#undef BX_VAL
#undef BX_INT
#undef BX_BOOL
#undef BX_STR
#undef BX_NONE

struct Tables {
  util::Vector<DeclSocket, 1> sockets;
  util::Vector<DeclSetting, 1> settings;
  util::Vector<NodeDecl, 1> nodes;
};

const Tables &tables()
{
  static const Tables t = [] {
    Tables t;
    /* Spans point into the vectors, so fill them first, then make the nodes. */
    struct Range {
      const char *idname;
      const char *name;
      float width;
      bool has_sockets;
      int64_t in0, in1, out0, out1, set0, set1;
    };
    util::Vector<Range, 1> ranges;
    Range cur{};
    Tag section = Tag::End;
    for (const Entry &e : ENTRIES) {
      switch (e.tag) {
      case Tag::Node:
        cur = Range{e.a, e.b, e.value.v[0], false, 0, 0, 0, 0, 0, 0};
        break;
      case Tag::Inputs:
        cur.has_sockets = true;
        cur.in0 = cur.in1 = int64_t(t.sockets.size());
        section = e.tag;
        break;
      case Tag::Outputs:
        cur.out0 = cur.out1 = int64_t(t.sockets.size());
        section = e.tag;
        break;
      case Tag::Settings:
        cur.set0 = cur.set1 = int64_t(t.settings.size());
        section = e.tag;
        break;
      case Tag::Socket:
        t.sockets.append(DeclSocket{e.a, e.b, e.c, e.value});
        (section == Tag::Inputs ? cur.in1 : cur.out1) = int64_t(t.sockets.size());
        break;
      case Tag::Setting:
        t.settings.append(DeclSetting{e.a, e.value});
        cur.set1 = int64_t(t.settings.size());
        break;
      case Tag::End:
        ranges.append(cur);
        section = Tag::End;
        break;
      }
    }
    for (const Range &r : ranges) {
      NodeDecl d;
      d.idname = r.idname;
      d.name = r.name;
      d.width = r.width;
      d.has_sockets = r.has_sockets;
      d.inputs =
          std::span<const DeclSocket>(t.sockets.data() + r.in0, size_t(r.in1 - r.in0));
      d.outputs =
          std::span<const DeclSocket>(t.sockets.data() + r.out0, size_t(r.out1 - r.out0));
      d.settings = std::span<const DeclSetting>(t.settings.data() + r.set0,
                                                size_t(r.set1 - r.set0));
      t.nodes.append(d);
    }
    return t;
  }();
  return t;
}

/* The items of one enum table, or an empty span. */
std::span<const EnumEntry> enum_items(std::string_view owner, std::string_view prop)
{
  const size_t n = sizeof(ENUMS) / sizeof(ENUMS[0]);
  for (size_t i = 0; i < n; i++) {
    if (!ENUMS[i].owner || owner != ENUMS[i].owner || prop != ENUMS[i].prop) {
      continue;
    }
    size_t end = i + 1;
    while (end < n && !ENUMS[end].owner) {
      end++;
    }
    return std::span<const EnumEntry>(ENUMS + i + 1, end - i - 1);
  }
  return {};
}

} // namespace

const NodeDecl *find_decl(std::string_view idname)
{
  for (const NodeDecl &d : tables().nodes) {
    if (idname == d.idname) {
      return &d;
    }
  }
  return nullptr;
}

const DeclValue *decl_setting(const NodeDecl &d, std::string_view name)
{
  for (const DeclSetting &s : d.settings) {
    if (name == s.name) {
      return &s.value;
    }
  }
  return nullptr;
}

const char *enum_word(std::string_view owner, std::string_view prop, int64_t value)
{
  for (const EnumEntry &e : enum_items(owner, prop)) {
    if (e.value == value) {
      return e.word;
    }
  }
  return nullptr;
}

int64_t enum_value(std::string_view owner, std::string_view prop, std::string_view word)
{
  for (const EnumEntry &e : enum_items(owner, prop)) {
    if (word == e.word) {
      return e.value;
    }
  }
  return -1;
}

} // namespace bx::material
