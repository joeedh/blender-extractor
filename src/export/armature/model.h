#pragma once

/** \file
 * The normalized armature model (docs/data-model.md): what `export armature` produces,
 * whatever Blender version wrote the file.
 */

#include "export/transform.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdint>

namespace bx::armature {

using exporter::Mat4;

/** `BoneColor`: a palette index, and the custom colors (0..1) when it is -1. */
struct BoneColor {
  int palette = 0;
  float normal[3] = {0, 0, 0};
  float select[3] = {0, 0, 0};
  float active[3] = {0, 0, 0};
};

struct Bone {
  util::string name;
  int parent = -1; ///< index into `Armature::bones`
  float head[3] = {0, 0, 0};
  float tail[3] = {0, 0, 0};
  float roll = 0;
  Mat4 matrix;
  float length = 0;
  bool use_deform = true;
  bool use_connect = false;
  bool inherit_rotation = true;
  int inherit_scale = 0;
  bool use_local_location = true;
  bool use_relative_parent = false;
  float envelope_distance = 0;
  float envelope_weight = 0;
  float head_radius = 0;
  float tail_radius = 0;
  int bbone_segments = 1;
  util::Vector<int, 4> collections; ///< indices into `Armature::collections`
  BoneColor color;
};

struct BoneCollection {
  util::string name;
  int parent = -1;
  bool visible = true;
};

struct Warning {
  util::string code;
  util::string message;
};

struct Armature {
  util::string name;
  int32_t block = -1;
  util::Vector<Bone, 0> bones;
  util::Vector<BoneCollection, 8> collections;
  int active_collection = -1; ///< index into `collections`, or -1
  util::Vector<Warning, 2> warnings;

  void warn(const char *code, const char *fmt, ...);
};

} // namespace bx::armature
