#pragma once

/** \file
 * Modifiers that Blender adds to an object when it loads an older file. Each rule is
 * reimplemented from what Blender's versioning produces, and checked by the oracle.
 */

#include "blend/view.h"
#include "export/object/model.h"

namespace bx::object {

/**
 * Adds, with `added_on_load`, the modifiers Blender 5.3 would add to object `ob` when it
 * loads this file:
 * - before 3.0.35, "Realize Instances 2.93 Legacy" after each Nodes modifier that has a
 *   node group and is followed by a modifier of another type;
 * - before 4.2.22, "Auto Smooth" on mesh objects whose mesh had auto smooth enabled, as
 *   long as nothing provides custom normals (the mesh, or a Weighted Normal, Normal Edit
 * or harden-normals Bevel modifier). With "Keep Sharp", a Weighted Normal modifier gets
 * one before the last modifier instead.
 */
void add_load_time_modifiers(const BlendFile &f, const StructView &ob, Object &o);

} // namespace bx::object
