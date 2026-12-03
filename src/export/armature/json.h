#pragma once

/** \file
 * The `export armature` document (docs/data-model.md).
 */

#include "export/armature/build.h"
#include "value/json_writer.h"

#include <span>
#include <string_view>

namespace bx::armature {

void write_armature_json(JsonWriter &w, const BlendFile &f, const Armature &a);

/**
 * Writes the document for the local armatures named in `names`, or for every exportable
 * armature when `names` is empty. Names are checked before anything is written.
 */
Status write_armature_document(JsonWriter &w,
                               const BlendFile &f,
                               std::string_view file_label,
                               std::span<const std::string_view> names,
                               bool linked);

} // namespace bx::armature
