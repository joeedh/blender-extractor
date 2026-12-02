#include "value/schema.h"

namespace bx {

namespace {

void write_member(JsonWriter &w, const Sdna &sdna, const Member &m)
{
  w.begin_object();
  w.field("name", m.decl.id);
  w.field("decl", m.decl.decl);
  w.field("type", sdna.type_name(m.type_index));
  w.field("kind", member_kind_name(m.kind));
  w.field("offset", m.offset);
  w.field("size", m.size);
  if (m.decl.is_pointer()) {
    w.field("pointer_depth", int(m.decl.pointer_depth) + (m.decl.paren_pointer ? 1 : 0));
    if (m.decl.paren_pointer) {
      w.field("function_or_array_pointer", true);
    }
  }
  if (m.decl.ndims) {
    w.key("dims");
    w.begin_array(true);
    for (int i = 0; i < m.decl.ndims; i++) {
      w.value(m.decl.dims[i]);
    }
    w.end_array();
  }
  w.end_object();
}

} // namespace

void write_struct_schema(JsonWriter &w, const Sdna &sdna, int struct_index)
{
  const StructDef &def = sdna.struct_at(struct_index);
  w.begin_object();
  w.field("name", def.name);
  w.field("size", def.size);
  if (def.computed_size != def.size) {
    w.field("computed_size", def.computed_size);
  }
  w.key("members");
  w.begin_array();
  for (const Member &m : sdna.members(struct_index)) {
    write_member(w, sdna, m);
  }
  w.end_array();
  w.end_object();
}

} // namespace bx
