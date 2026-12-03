#pragma once

/** \file
 * The normalized object model (docs/data-model.md): what `export object` produces,
 * whatever Blender version wrote the file. References to other IDs are kept as block
 * indices and written as IdRefs.
 */

#include "export/armature/model.h"
#include "export/transform.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdint>

namespace bx::object {

using exporter::Mat4;
using exporter::Rotation;

struct Warning {
  util::string code;
  util::string message;
};

/** A modifier or constraint, by name and type. */
struct Modifier {
  util::string name;
  const char *type = nullptr; ///< nullptr when the number is unknown
  int type_number = 0;
  bool show_viewport = true;
  bool show_render = true;
  bool added_on_load = false; ///< created by Blender's versioning when it loads the file
};

struct Constraint {
  util::string name;
  const char *type = nullptr;
  int type_number = 0;
  bool enabled = true;
  float influence = 1;
};

using armature::BoneColor;

struct PoseBone {
  util::string name;
  Rotation rotation;
  float location[3] = {0, 0, 0};
  float scale[3] = {1, 1, 1};
  Mat4 basis;
  int32_t custom_shape = -1;
  BoneColor color;
  util::Vector<Constraint, 2> constraints;
};

struct MaterialSlot {
  int32_t material = -1;
  bool object_link = false;
};

struct Object {
  util::string name;
  int32_t block = -1;

  int type = 0;
  int32_t data = -1;          ///< block of the data ID, or -1
  const char *data_kind = ""; ///< query word of the data's ID type

  int32_t parent = -1;
  int parent_type = 0;
  int parent_object_type = 0;
  util::string parent_bone;
  int vertices[3] = {0, 0, 0};
  Mat4 parent_inverse;

  Rotation rotation;
  Rotation delta_rotation;
  float location[3] = {0, 0, 0};
  float delta_location[3] = {0, 0, 0};
  float scale[3] = {1, 1, 1};
  float delta_scale[3] = {1, 1, 1};
  Mat4 basis;
  bool has_world = false;
  Mat4 world;
  bool has_saved_world = false;
  Mat4 saved_world;

  bool hide_viewport = false;
  bool hide_render = false;
  bool hide_select = false;
  int instance_type = 0; ///< `transflag` instancing bits
  int32_t instance_collection = -1;

  util::Vector<MaterialSlot, 4> material_slots;
  util::Vector<Modifier, 4> modifiers;
  util::Vector<Constraint, 2> constraints;
  bool animated = false;
  bool has_pose = false;
  util::Vector<PoseBone, 0> pose;
  util::Vector<Warning, 2> warnings;

  void warn(const char *code, const char *fmt, ...);
};

} // namespace bx::object
