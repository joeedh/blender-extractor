#pragma once

/** \file Builds the normalized mesh model from a mesh ID block. */

#include "blend/blend_file.h"
#include "export/document.h"
#include "export/mesh/model.h"

namespace bx::mesh {

inline constexpr exporter::IdKind MESH_KIND = {{'M', 'E'}, "Mesh", "mesh"};

/**
 * Exports the mesh ID in `block`. It never fails: whatever cannot be read becomes an
 * `unsupported` entry or a warning in the result.
 *
 * `corner_normals` are computed for meshes with custom normals, or for every mesh with
 * faces when `all_normals` is set.
 */
Mesh export_mesh(const BlendFile &f, int32_t block, bool all_normals = false);

/** True for a mesh ID stored with its own data: local, and not a library override. */
bool is_exportable_mesh(const BlendFile &f, int32_t block);

} // namespace bx::mesh
