#pragma once

/** \file
 * The material model as JSON (docs/data-model-material.md).
 */

#include "base/status.h"
#include "export/material/model.h"
#include "value/json_writer.h"

#include <span>
#include <string_view>

namespace bx::material {

void write_material_json(JsonWriter &w, const BlendFile &f, const Material &m);
void write_node_group_json(JsonWriter &w, const BlendFile &f, const NodeGroup &g);

/** The `export material` document for the materials named in `names`, or all. */
Status write_material_document(JsonWriter &w,
                               const BlendFile &f,
                               std::string_view file_label,
                               std::span<const std::string_view> names,
                               bool linked);

/** One material, as a query's `export(material)` writes it. */
void write_one_material(JsonWriter &w, const BlendFile &f, int32_t block);

} // namespace bx::material
