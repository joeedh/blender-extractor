/* `blendex query FILE EXPR`: evaluates a query (docs/query.md) and prints JSON. */

#include "blend/blend_file.h"
#include "blend/libraries.h"
#include "cli/commands.h"
#include "fileio/file_bytes.h"
#include "query/eval.h"

#include <cstdio>

namespace bx::cli {

namespace {

/* The query text from a file or stdin, which avoids shell quoting problems. */
Status read_query_text(const char *path, util::Vector<char, 256> &out)
{
  if (path[0] == '-' && path[1] == 0) {
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), stdin)) > 0) {
      for (size_t i = 0; i < n; i++) {
        out.append(buf[i]);
      }
    }
    return Status::ok();
  }
  Result<ByteBuffer> bytes = read_file(path);
  if (!bytes.is_ok()) {
    return Status::error(ErrorCode::Usage,
                         "cannot read the query file: %s",
                         bytes.status().message().c_str());
  }
  for (uint8_t c : bytes->span()) {
    out.append(char(c));
  }
  return Status::ok();
}

} // namespace

Status run_query(int argc, char **argv)
{
  util::Vector<const char *, 8> args;
  CommonOptions opts;
  if (Status st = parse_common(argc, argv, args, opts); !st.is_ok()) {
    return st;
  }
  const size_t want = opts.query_file ? 1 : 2;
  if (args.size() != want) {
    return Status::error(
        ErrorCode::Usage,
        "usage: blendex query FILE EXPR [--depth N] [--max-items N] [--full] "
        "[--compact] [--no-libraries], or blendex query FILE --query-file PATH|-");
  }
  util::Vector<char, 256> text;
  if (opts.query_file) {
    if (Status st = read_query_text(opts.query_file, text); !st.is_ok()) {
      return st;
    }
  } else {
    for (const char *c = args[1]; *c; c++) {
      text.append(*c);
    }
  }

  Result<BlendFile> opened = BlendFile::open(args[0]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  DiskLoader loader;
  const util::string path = absolute_path(args[0]);
  Libraries libs(*opened, path.c_str(), opts.no_libraries ? nullptr : &loader);
  MaterializeOptions mopts;
  mopts.depth = opts.depth;
  mopts.max_items = opts.max_items;
  mopts.full = opts.full;
  JsonWriter w(stdout, opts.pretty);
  return query::run_query(*opened, std::string_view(text.data(), text.size()), mopts, w);
}

} // namespace bx::cli
