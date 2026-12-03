#pragma once

/** \file
 * The kinds of `export` document, by name ("mesh", "object", "armature"), so the CLI,
 * the query language and the TypeScript API choose among them the same way.
 */

#include "blend/blend_file.h"
#include "export/document.h"
#include "export/mesh/model_json.h"

#include <span>
#include <string_view>

namespace bx::exporter {

enum class Kind { Mesh, Object, Armature, Material };

/** False for a word that names no kind. */
bool parse_kind(std::string_view word, Kind &out);

/** The kinds, for messages: "mesh, object, armature or material". */
const char *kind_list();

/** The ID type a kind exports. */
const IdKind &id_kind(Kind kind);

/**
 * Writes one exported ID of `kind` (the ID in `block`), as it appears in the document's
 * list. The caller checks that the block is an exportable ID of that kind.
 */
void write_one(JsonWriter &w,
               const BlendFile &f,
               Kind kind,
               int32_t block,
               const mesh::JsonOptions &mesh_opts);

/**
 * Writes the export document of `kind` for the IDs named in `names`, or for all of them.
 * `mesh_opts` applies to meshes only (buffer mode, elision). Names are checked before
 * anything is written. With `linked`, the IDs Blender would load from the file's
 * libraries follow the local ones, and a `libraries` list is added.
 */
Status write_document(JsonWriter &w,
                      const BlendFile &f,
                      Kind kind,
                      std::string_view file_label,
                      std::span<const std::string_view> names,
                      bool linked,
                      const mesh::JsonOptions &mesh_opts);

} // namespace bx::exporter
