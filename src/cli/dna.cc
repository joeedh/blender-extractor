/* `blendex dna FILE [STRUCT]`: the file's own schema, as stored. */

#include "blend/blend_file.h"
#include "cli/commands.h"
#include "value/json_writer.h"

namespace bx::cli {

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

Status run_dna(int argc, char **argv)
{
  util::Vector<const char *, 8> args;
  CommonOptions opts;
  if (Status st = parse_common(argc, argv, args, opts); !st.is_ok()) {
    return st;
  }
  if (args.size() < 1 || args.size() > 2) {
    return Status::error(ErrorCode::Usage,
                         "usage: blendex dna FILE [STRUCT] [--compact]");
  }
  Result<BlendFile> opened = BlendFile::open(args[0]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  const Sdna &sdna = opened->sdna();
  JsonWriter w(stdout, opts.pretty);

  if (args.size() == 2) {
    const int s = sdna.find_struct(args[1]);
    if (s == -1) {
      return Status::error(
          ErrorCode::Query, "no struct named '%s' in this file", args[1]);
    }
    const StructDef &def = sdna.struct_at(s);
    w.begin_object();
    w.field("name", def.name);
    w.field("size", def.size);
    if (def.computed_size != def.size) {
      w.field("computed_size", def.computed_size);
    }
    w.key("members");
    w.begin_array();
    for (const Member &m : sdna.members(s)) {
      write_member(w, sdna, m);
    }
    w.end_array();
    w.end_object();
    w.finish();
    return Status::ok();
  }

  /* The full schema is a reference listing, so --max-items does not apply. */
  w.begin_object();
  w.field("pointer_size", sdna.pointer_size());
  w.key("structs");
  w.begin_array();
  for (int s = 0; s < sdna.struct_count(); s++) {
    const StructDef &def = sdna.struct_at(s);
    w.begin_object();
    w.field("name", def.name);
    w.field("size", def.size);
    w.field("members", def.member_count);
    w.end_object();
  }
  w.end_array();
  w.end_object();
  w.finish();
  return Status::ok();
}

} // namespace bx::cli
