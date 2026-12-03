#include "export/mesh/model.h"

#include <cstdarg>
#include <cstdio>

namespace bx::mesh {

const char *domain_name(Domain d)
{
  switch (d) {
  case Domain::Point:
    return "point";
  case Domain::Edge:
    return "edge";
  case Domain::Face:
    return "face";
  case Domain::Corner:
    return "corner";
  }
  return "point";
}

const AttrTypeInfo &attr_type_info(AttrType t)
{
  static const AttrTypeInfo table[] = {
      {"bool", Prim::U8, 1},
      {"int8", Prim::I8, 1},
      {"int32", Prim::I32, 1},
      {"int32x2", Prim::I32, 2},
      {"int16x2", Prim::I16, 2},
      {"float", Prim::F32, 1},
      {"float2", Prim::F32, 2},
      {"float3", Prim::F32, 3},
      {"float4", Prim::F32, 4},
      {"color_float", Prim::F32, 4},
      {"color_byte", Prim::U8, 4},
      {"quaternion", Prim::F32, 4},
      {"float4x4", Prim::F32, 16},
      {"string", Prim::Char, 1},
  };
  return table[int(t)];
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
  case Prim::None:
  case Prim::Void:
    return 0;
  default:
    return 1;
  }
}

util::string make_string(std::string_view s)
{
  util::string out;
  for (char c : s) {
    out += c;
  }
  return out;
}

Attribute &
Mesh::add(std::string_view name, Domain d, AttrType t, int64_t count, const char *source)
{
  Attribute a;
  a.name = make_string(name);
  a.domain = d;
  a.type = t;
  a.count = count;
  a.source = util::string(source);
  const size_t bytes = size_t(count) * size_t(attr_type_bytes(t));
  a.data = ByteBuffer(bytes);
  if (bytes) {
    memset(a.data.data(), 0, bytes);
  }
  attributes.append(std::move(a));
  return attributes[attributes.size() - 1];
}

Attribute *Mesh::find(std::string_view name, Domain d)
{
  for (Attribute &a : attributes) {
    if (a.domain == d && view(a.name) == name) {
      return &a;
    }
  }
  return nullptr;
}

void Mesh::warn(const char *code, const char *fmt, ...)
{
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  Warning w;
  w.code = util::string(code);
  w.message = util::string(buf);
  warnings.append(std::move(w));
}

} // namespace bx::mesh
