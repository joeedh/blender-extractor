/* `blendex dna FILE [STRUCT]`: the file's own schema, as stored. */

#include "blend/blend_file.h"
#include "cli/commands.h"
#include "format/aliases.h"
#include "value/json_writer.h"
#include "value/schema.h"

namespace bx::cli {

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
    const int s = find_struct_any(sdna, args[1]);
    if (s == -1) {
      return Status::error(
          ErrorCode::Query, "no struct named '%s' in this file", args[1]);
    }
    write_struct_schema(w, sdna, s);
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
