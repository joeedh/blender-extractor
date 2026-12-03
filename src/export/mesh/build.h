#pragma once

/** \file Builds the normalized mesh model from a mesh ID block. */

#include "blend/blend_file.h"
#include "export/mesh/model.h"

namespace bx::mesh {

/**
 * Exports the mesh ID in `block`. It never fails: whatever cannot be read becomes an
 * `unsupported` entry or a warning in the result.
 */
Mesh export_mesh(const BlendFile &f, int32_t block);

/**
 * If the mesh in `block` is a library override, the ID block it overrides (a mesh linked
 * from another file), else -1. Blender rebuilds an override's data from that reference
 * when it loads the file, so the override's own layers are not its real data.
 */
int32_t override_reference(const BlendFile &f, int32_t block);

/** True for a mesh ID stored with its own data: local, and not a library override. */
bool is_exportable_mesh(const BlendFile &f, int32_t block);

} // namespace bx::mesh
