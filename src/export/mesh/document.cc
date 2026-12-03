#include "export/mesh/document.h"

#include "export/mesh/build.h"

#include <cstdio>

namespace bx::mesh {

namespace {

bool is_mesh(const BlendFile &f, int32_t b)
{
  return f.id_code(f.blocks()[b]) == BlockCode::id('M', 'E');
}

std::string_view short_name(const BlendFile &f, int32_t b)
{
  const std::string_view full = f.id_name(f.blocks()[b]);
  return full.size() >= 2 ? full.substr(2) : full;
}

bool is_local(const BlendFile &f, int32_t b)
{
  const BlockInfo &info = f.blocks()[b];
  return info.library < 0 && f.block_struct_name(info) == "Mesh";
}

void write_library(JsonWriter &w, const BlendFile &f, int32_t b)
{
  const BlockInfo &info = f.blocks()[b];
  if (info.library >= 0) {
    w.field("library", f.library_path(f.blocks()[info.library]));
  }
}

/* Finds the local mesh called `want`, or explains why it can't be exported. */
Status find_mesh(const BlendFile &f, std::string_view want, int32_t &found)
{
  found = -1;
  for (int32_t b : f.id_blocks()) {
    if (is_mesh(f, b) && is_local(f, b) && short_name(f, b) == want) {
      found = b;
      break;
    }
  }
  if (found < 0) {
    return Status::error(ErrorCode::Query,
                         "no local mesh named '%.*s'; list them with the query "
                         "'mesh[*].name'",
                         int(want.size()),
                         want.data());
  }
  const int32_t ref = override_reference(f, found);
  if (ref >= 0) {
    const BlockInfo &ri = f.blocks()[ref];
    const std::string_view lib =
        ri.library >= 0 ? f.library_path(f.blocks()[ri.library]) : std::string_view();
    return Status::error(ErrorCode::Query,
                         "mesh '%.*s' is a library override of '%.*s' in %.*s; Blender "
                         "rebuilds its data from there, so export it from that file",
                         int(want.size()),
                         want.data(),
                         int(short_name(f, ref).size()),
                         short_name(f, ref).data(),
                         int(lib.size()),
                         lib.data());
  }
  return Status::ok();
}

} // namespace

Status write_export(JsonWriter &w,
                    const BlendFile &f,
                    std::string_view file_label,
                    std::span<const std::string_view> names,
                    const JsonOptions &opts)
{
  util::Vector<int32_t, 16> chosen;
  for (std::string_view want : names) {
    int32_t found;
    if (Status st = find_mesh(f, want, found); !st.is_ok()) {
      return st;
    }
    chosen.append(found);
  }
  const bool all = names.empty();
  if (all) {
    for (int32_t b : f.id_blocks()) {
      if (is_exportable_mesh(f, b)) {
        chosen.append(b);
      }
    }
  }

  w.begin_object();
  w.field("file", file_label);
  char ver[32];
  const int v = f.header().version;
  snprintf(ver, sizeof(ver), "%d.%d.%d", v / 100, v % 100, f.global().subversion);
  w.field("blender", std::string_view(ver));
  w.key("meshes");
  w.begin_array();
  for (int32_t b : chosen) {
    const Mesh m = export_mesh(f, b);
    write_mesh_json(w, m, opts);
  }
  w.end_array();
  w.key("linked");
  w.begin_array();
  if (all) {
    for (int32_t b : f.id_blocks()) {
      if (!is_mesh(f, b) || is_exportable_mesh(f, b)) {
        continue;
      }
      w.begin_object();
      w.field("name", short_name(f, b));
      write_library(w, f, b);
      const int32_t ref = is_local(f, b) ? override_reference(f, b) : -1;
      if (ref >= 0) {
        w.key("override_of");
        w.begin_object();
        w.field("name", short_name(f, ref));
        write_library(w, f, ref);
        w.end_object();
      }
      w.end_object();
    }
  }
  w.end_array();
  if (opts.buffer) {
    w.key("buffer");
    w.begin_object();
    w.field("bytes", opts.buffer->size());
    w.end_object();
  }
  w.end_object();
  return Status::ok();
}

} // namespace bx::mesh
