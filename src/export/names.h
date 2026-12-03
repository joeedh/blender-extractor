#pragma once

/** \file
 * Names for the enum values stored in a .blend file, as the exporters write them:
 * Blender's Python identifier, lowercased ("subsurf", "child_of", "axis_angle").
 *
 * Each function returns nullptr for a value it does not know (a retired modifier type, or
 * a value from a newer Blender), so the caller can say so in a warning.
 */

namespace bx::exporter {

const char *object_type_name(int type);
const char *modifier_type_name(int type);
const char *constraint_type_name(int type);

/** `Object.rotmode` and `bPoseChannel.rotmode`: "quaternion", "xyz" ... "zyx",
 * "axis_angle". */
const char *rotation_mode_name(int mode);

/** `Object.partype & 15`. A skeleton parent is "lattice" when the parent object is a
 * lattice, and "armature" otherwise, as Blender's Python API names it. */
const char *parent_type_name(int partype, int parent_object_type);

/** `BoneColor.palette_index`: "default" (0), "theme01" to "theme20", "custom" (-1). */
const char *bone_palette_name(int index);

/** `Bone.inherit_scale_mode`: "full", "fix_shear", "average", "none", "none_legacy",
 * "aligned". */
const char *inherit_scale_name(int mode);

} // namespace bx::exporter
