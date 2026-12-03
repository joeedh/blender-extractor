#pragma once

/** \file
 * A node group's interface: its input and output sockets and panels, as Blender 5.3
 * shows them (`NodeTree.interface.items_tree`).
 */

#include "export/material/model.h"

namespace bx::material {

/**
 * Reads the interface of node tree `ntree` into `out`, depth first.
 *
 * Files before 4.0 (400.20) store two socket lists instead. Blender turns them into
 * items on load, outputs first, with the socket type's subtype dropped
 * (`NodeSocketFloatFactor` becomes `NodeSocketFloat`).
 */
void read_interface(const BlendFile &f,
                    const StructView &ntree,
                    util::Vector<InterfaceItem, 4> &out);

} // namespace bx::material
