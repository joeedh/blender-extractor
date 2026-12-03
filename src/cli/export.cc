/* `blendex export mesh FILE [NAME...]`: meshes in the normalized model
 * (docs/data-model.md). With `--buffer PATH`, bulk arrays go to PATH as binary and the
 * JSON refers to them by offset (docs/output-format.md, "Buffer mode"). */

#include "blend/blend_file.h"
#include "cli/commands.h"
#include "export/mesh/document.h"
#include "fileio/file_bytes.h"

#include <cstdio>
#include <cstring>

namespace bx::cli {

namespace {

/* The binary half of buffer mode, written to a file. Text never comes here: the JSON
 * writer goes straight to stdout. */
class FileSink : public ByteSink {
public:
  explicit FileSink(FILE *f) : f_(f)
  {
  }
  void text(std::span<const uint8_t>) override
  {
  }
  void binary(std::span<const uint8_t> bytes) override
  {
    if (!failed_ && fwrite(bytes.data(), 1, bytes.size(), f_) != bytes.size()) {
      failed_ = true;
    }
  }
  bool failed() const override
  {
    return failed_;
  }

private:
  FILE *f_;
  bool failed_ = false;
};

} // namespace

Status run_export(int argc, char **argv)
{
  util::Vector<const char *, 8> args;
  CommonOptions opts;
  if (Status st = parse_common(argc, argv, args, opts); !st.is_ok()) {
    return st;
  }
  if (args.size() < 2 || strcmp(args[0], "mesh") != 0) {
    return Status::error(ErrorCode::Usage,
                         "usage: blendex export mesh FILE [NAME...] [--max-items N] "
                         "[--compact] [--buffer PATH]");
  }
  Result<BlendFile> opened = BlendFile::open(args[1]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  util::Vector<std::string_view, 8> names;
  for (size_t i = 2; i < args.size(); i++) {
    names.append(std::string_view(args[i]));
  }

  FILE *buffer_file = nullptr;
  if (opts.buffer_path) {
    buffer_file = open_for_writing(opts.buffer_path);
    if (!buffer_file) {
      return Status::error(ErrorCode::Io, "cannot write '%s'", opts.buffer_path);
    }
  }
  FileSink sink(buffer_file);
  BinaryOut binary(sink);
  mesh::JsonOptions jopts;
  jopts.max_items = opts.max_items_set ? opts.max_items : -1;
  jopts.buffer = buffer_file ? &binary : nullptr;

  JsonWriter w(stdout, opts.pretty);
  Status st = mesh::write_export(
      w, *opened, args[1], {names.data(), size_t(names.size())}, jopts);
  if (st.is_ok()) {
    w.finish();
  }
  if (buffer_file && fclose(buffer_file) != 0 && st.is_ok()) {
    st = Status::error(ErrorCode::Io, "cannot write '%s'", opts.buffer_path);
  }
  if (sink.failed() && st.is_ok()) {
    st = Status::error(ErrorCode::Io, "cannot write '%s'", opts.buffer_path);
  }
  return st;
}

} // namespace bx::cli
