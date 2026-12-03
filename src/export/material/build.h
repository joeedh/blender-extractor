#pragma once

/** \file
 * Building the material model for one material or node group: read the stored tree,
 * apply the load-time rules around the socket sync, and finish the settings.
 */

#include "export/document.h"
#include "export/material/model.h"
#include "export/material/settings.h"

namespace bx::material {

extern const exporter::IdKind MATERIAL_KIND;
extern const exporter::IdKind NODE_GROUP_KIND;

void export_material(const BlendFile &f,
                     int32_t block,
                     const FileFacts &facts,
                     Material &out);

void export_node_group(const BlendFile &f,
                       int32_t block,
                       const FileFacts &facts,
                       NodeGroup &out);

/** True for a local node tree ID that is a shader tree. */
bool is_shader_group(const BlendFile &f, int32_t block);

/**
 * The shader node groups to export with `materials`: every local one when `all`, else
 * those the materials use, directly or through other groups. In file order.
 */
void groups_for(const BlendFile &f,
                std::span<const int32_t> materials,
                bool all,
                util::Vector<int32_t, 16> &out);

} // namespace bx::material
