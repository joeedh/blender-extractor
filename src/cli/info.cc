/* `blendex info FILE`: what a file is, without decoding any data block. */

#include "blend/info.h"
#include "blend/blend_file.h"
#include "cli/commands.h"
#include "value/json_writer.h"

#include <cstdio>

namespace bx::cli {

Status run_info(int argc, char **argv)
{
  util::Vector<const char *, 8> args;
  CommonOptions opts;
  if (Status st = parse_common(argc, argv, args, opts); !st.is_ok()) {
    return st;
  }
  if (args.size() != 1) {
    return Status::error(ErrorCode::Usage, "usage: blendex info FILE [--compact]");
  }
  Result<BlendFile> opened = BlendFile::open(args[0]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  JsonWriter w(stdout, opts.pretty);
  write_info(w, *opened, args[0], opts.max_items);
  w.finish();
  return Status::ok();
}

} // namespace bx::cli
