#include "export/mesh/document.h"

#include "export/mesh/build.h"

namespace bx::mesh {

Status write_export(JsonWriter &w,
                    const BlendFile &f,
                    std::string_view file_label,
                    std::span<const std::string_view> names,
                    bool linked,
                    const JsonOptions &opts)
{
  util::Vector<int32_t, 16> chosen;
  if (Status st = exporter::choose(f, MESH_KIND, names, chosen); !st.is_ok()) {
    return st;
  }
  exporter::begin_document(w, f, file_label);
  w.key("meshes");
  w.begin_array();
  for (int32_t b : chosen) {
    const Mesh m = export_mesh(f, b, opts.all_normals);
    write_mesh_json(w, m, opts);
  }
  util::Vector<exporter::LinkedEntry, 16> extra;
  if (linked) {
    exporter::linked_entries(f, MESH_KIND, extra);
  }
  for (const exporter::LinkedEntry &e : extra) {
    write_mesh_json(w, export_mesh(*e.file, e.block, opts.all_normals), opts);
  }
  w.end_array();
  exporter::write_linked(w, f, MESH_KIND, names.empty());
  if (linked) {
    exporter::write_libraries(w, f);
  }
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
