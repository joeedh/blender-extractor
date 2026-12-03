#pragma once

/** \file
 * The `export object` document (docs/data-model.md): the chosen objects, every
 * collection and scene, and the objects that can't be exported here.
 */

#include "export/object/build.h"
#include "value/json_writer.h"

#include <span>
#include <string_view>

namespace bx::object {

/** A 4x4 matrix as 4 rows of 4, as `mathutils.Matrix` prints it. */
void write_matrix(JsonWriter &w, const Mat4 &m);
void write_bone_color(JsonWriter &w, const BoneColor &c);

void write_object_json(JsonWriter &w, const BlendFile &f, const Object &o);
/** `"collections": [...]`: every local collection that is not a library override. */
void write_collections(JsonWriter &w, const BlendFile &f);
/** `"scenes": [...]`: each local scene's master collection. */
void write_scenes(JsonWriter &w, const BlendFile &f);

/**
 * Writes the document for the local objects named in `names`, or for every exportable
 * object when `names` is empty. Names are checked before anything is written.
 */
Status write_object_document(JsonWriter &w,
                             const BlendFile &f,
                             std::string_view file_label,
                             std::span<const std::string_view> names);

} // namespace bx::object
