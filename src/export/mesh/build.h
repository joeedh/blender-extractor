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
 */
Mesh export_mesh(const BlendFile &f, int32_t block);

/** True for a mesh ID stored with its own data: local, and not a library override. */
bool is_exportable_mesh(const BlendFile &f, int32_t block);

} // namespace bx::mesh
