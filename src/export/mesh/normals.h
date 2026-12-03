#pragma once

/** \file
 * Corner normals as Blender 5.3's `Mesh.corner_normals` gives them, computed from the
 * final model: face normals, vertex normals, corner fans split at sharp edges, and the
 * decoding of int16x2 custom normals (`docs/data-model.md`, "Corner normals").
 */

#include "export/mesh/model.h"

namespace bx::mesh {

/** True when the mesh has a `custom_normal` attribute (int16x2 or float3). */
bool has_custom_normals(const Mesh &m);

/**
 * Fills `m.corner_normals` (float3 per corner) and sets `m.has_corner_normals`. Does
 * nothing for a mesh without faces or without topology.
 */
void compute_corner_normals(Mesh &m);

} // namespace bx::mesh
