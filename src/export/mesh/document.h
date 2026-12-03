#pragma once

/** \file
 * The `export mesh` document (`blendex export mesh`, and `exportMeshes()` in the
 * TypeScript API): the chosen meshes in the normalized model (docs/data-model.md), plus
 * the meshes that can't be exported here because they are linked or overridden.
 */

#include "blend/blend_file.h"
#include "export/mesh/model_json.h"

#include <span>
#include <string_view>

namespace bx::mesh {

/**
 * Writes the export document for the local meshes named in `names`, or for every
 * exportable mesh when `names` is empty. `file_label` is the path or name to report.
 *
 * A name that is not a local mesh, or that is a library override, is an error. Names are
 * checked before anything is written, so on error `w` is untouched. With `linked`, the
 * meshes Blender would load from the file's libraries follow, each with `library`.
 */
Status write_export(JsonWriter &w,
                    const BlendFile &f,
                    std::string_view file_label,
                    std::span<const std::string_view> names,
                    bool linked,
                    const JsonOptions &opts);

} // namespace bx::mesh
