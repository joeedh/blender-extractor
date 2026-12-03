/* `blendex export mesh FILE [NAME...]`: meshes in the normalized model
 * (docs/data-model.md). */

#include "blend/blend_file.h"
#include "cli/commands.h"
#include "export/mesh/build.h"
#include "export/mesh/model_json.h"

#include <cstdio>
#include <cstring>

namespace bx::cli {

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

bool exportable(const BlendFile &f, int32_t b)
{
  return mesh::is_exportable_mesh(f, b);
}

void write_library(JsonWriter &w, const BlendFile &f, int32_t b)
{
  const BlockInfo &info = f.blocks()[b];
  if (info.library >= 0) {
    w.field("library", f.library_path(f.blocks()[info.library]));
  }
}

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
                         "[--compact]");
  }
  Result<BlendFile> opened = BlendFile::open(args[1]);
  if (!opened.is_ok()) {
    return opened.status();
  }
  const BlendFile &f = *opened;

  util::Vector<int32_t, 16> chosen;
  for (size_t i = 2; i < args.size(); i++) {
    const std::string_view want(args[i]);
    int32_t found = -1;
    for (int32_t b : f.id_blocks()) {
      if (is_mesh(f, b) && is_local(f, b) && short_name(f, b) == want) {
        found = b;
        break;
      }
    }
    if (found >= 0 && mesh::override_reference(f, found) >= 0) {
      const int32_t ref = mesh::override_reference(f, found);
      const BlockInfo &ri = f.blocks()[ref];
      const std::string_view lib =
          ri.library >= 0 ? f.library_path(f.blocks()[ri.library]) : std::string_view();
      return Status::error(ErrorCode::Query,
                           "mesh '%s' is a library override of '%.*s' in %.*s; Blender "
                           "rebuilds its data from there, so export it from that file",
                           args[i],
                           int(short_name(f, ref).size()),
                           short_name(f, ref).data(),
                           int(lib.size()),
                           lib.data());
    }
    if (found < 0) {
      return Status::error(ErrorCode::Query,
                           "no local mesh named '%s'; list them with: blendex query FILE "
                           "'mesh[*].name'",
                           args[i]);
    }
    chosen.append(found);
  }
  const bool all = chosen.size() == 0;
  if (all) {
    for (int32_t b : f.id_blocks()) {
      if (exportable(f, b)) {
        chosen.append(b);
      }
    }
  }

  mesh::JsonOptions jopts;
  jopts.max_items = opts.max_items_set ? opts.max_items : -1;
  JsonWriter w(stdout, opts.pretty);
  w.begin_object();
  w.field("file", std::string_view(args[1]));
  char ver[32];
  const int v = f.header().version;
  snprintf(ver, sizeof(ver), "%d.%d.%d", v / 100, v % 100, f.global().subversion);
  w.field("blender", std::string_view(ver));
  w.key("meshes");
  w.begin_array();
  for (int32_t b : chosen) {
    const mesh::Mesh m = mesh::export_mesh(f, b);
    mesh::write_mesh_json(w, m, jopts);
  }
  w.end_array();
  w.key("linked");
  w.begin_array();
  if (all) {
    for (int32_t b : f.id_blocks()) {
      if (!is_mesh(f, b) || exportable(f, b)) {
        continue;
      }
      w.begin_object();
      w.field("name", short_name(f, b));
      write_library(w, f, b);
      const int32_t ref = is_local(f, b) ? mesh::override_reference(f, b) : -1;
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
  w.end_object();
  w.finish();
  return Status::ok();
}

} // namespace bx::cli
