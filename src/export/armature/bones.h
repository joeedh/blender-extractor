#pragma once

/** \file
 * Walking an armature's bone tree in Blender's order: depth-first, each bone before its
 * children, children in list order. Shared by the armature and object exporters.
 */

#include "blend/view.h"

#include "litestl/util/vector.h"

namespace bx::armature {

struct BoneVisit {
  StructView bone;
  int parent = -1; ///< index of the parent in visit order, or -1 for a root
};

/**
 * The bones of armature `arm` (a `bArmature` view), in visit order. The walk uses an
 * explicit stack and visits each bone at most once, so a corrupt tree that loops ends.
 */
void collect_bones(const BlendFile &f,
                   const StructView &arm,
                   util::Vector<BoneVisit, 64> &out);

} // namespace bx::armature
