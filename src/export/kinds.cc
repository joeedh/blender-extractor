#include "export/kinds.h"

#include "export/armature/json.h"
#include "export/material/build.h"
#include "export/material/json.h"
#include "export/mesh/build.h"
#include "export/mesh/document.h"
#include "export/object/json.h"

namespace bx::exporter {

bool parse_kind(std::string_view word, Kind &out)
{
  if (word == "mesh") {
    out = Kind::Mesh;
  } else if (word == "object") {
    out = Kind::Object;
  } else if (word == "armature") {
    out = Kind::Armature;
  } else if (word == "material") {
    out = Kind::Material;
  } else {
    return false;
  }
  return true;
}

const char *kind_list()
{
  return "mesh, object, armature or material";
}

const IdKind &id_kind(Kind kind)
{
  switch (kind) {
  case Kind::Mesh:
    return mesh::MESH_KIND;
  case Kind::Object:
    return object::OBJECT_KIND;
  case Kind::Armature:
    break;
  case Kind::Material:
    return material::MATERIAL_KIND;
  }
  return armature::ARMATURE_KIND;
}

void write_one(JsonWriter &w,
               const BlendFile &f,
               Kind kind,
               int32_t block,
               const mesh::JsonOptions &mesh_opts)
{
  switch (kind) {
  case Kind::Mesh:
    mesh::write_mesh_json(
        w, mesh::export_mesh(f, block, mesh_opts.all_normals), mesh_opts);
    return;
  case Kind::Object: {
    object::Builder builder(f);
    object::write_object_json(w, f, builder.get(block));
    return;
  }
  case Kind::Armature:
    armature::write_armature_json(w, f, armature::export_armature(f, block));
    return;
  case Kind::Material:
    material::write_one_material(w, f, block);
    return;
  }
}

Status write_document(JsonWriter &w,
                      const BlendFile &f,
                      Kind kind,
                      std::string_view file_label,
                      std::span<const std::string_view> names,
                      bool linked,
                      const mesh::JsonOptions &mesh_opts)
{
  switch (kind) {
  case Kind::Mesh:
    return mesh::write_export(w, f, file_label, names, linked, mesh_opts);
  case Kind::Object:
    return object::write_object_document(w, f, file_label, names, linked);
  case Kind::Armature:
    return armature::write_armature_document(w, f, file_label, names, linked);
  case Kind::Material:
    return material::write_material_document(w, f, file_label, names, linked);
  }
  return Status::error(ErrorCode::Usage, "unsupported export kind");
}

} // namespace bx::exporter
