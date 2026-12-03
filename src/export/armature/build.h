#pragma once

/** \file
 * Builds the normalized armature model, and the parts of the bone-collection conversion
 * that the object export shares (bone colors from pre-4.0 bone groups).
 */

#include "blend/blend_file.h"
#include "blend/view.h"
#include "export/armature/model.h"
#include "export/document.h"

namespace bx::armature {

inline constexpr exporter::IdKind ARMATURE_KIND = {{'A', 'R'}, "bArmature", "armature"};

/** Exports the armature ID in `block`. Never fails; problems become warnings. */
Armature export_armature(const BlendFile &f, int32_t block);

/** The `color` member (a `BoneColor`) of a bone or pose channel, or the default. */
BoneColor read_bone_color(const StructView &s);

/** True when the file stores bone colors in pose bone groups (before 4.0). */
bool colors_in_groups(const BlendFile &f);

/** The objects using armature `arm` that have a pose, in file order. */
void armature_users(const BlendFile &f, int32_t arm, util::Vector<int32_t, 4> &out);

/** The color of bone group `index` (1-based; 0 for none) of pose `pose`, as Blender 4.0
 * moves it onto bones. */
BoneColor group_color(const BlendFile &f, const StructView &pose, int64_t index);

} // namespace bx::armature
