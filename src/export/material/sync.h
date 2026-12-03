#pragma once

/** \file
 * The socket sync Blender runs on every node when it loads a file: the node's sockets
 * become those of its type's 5.3 declaration.
 *
 * - Sockets are matched by identifier, and take the declared name.
 * - A matched socket of the same base type keeps its value; of another type, it is
 *   replaced by the declared default. Links stay, since they name the identifier.
 * - Declared sockets the file lacks get the declared default.
 * - Stored sockets the declaration lacks are dropped, with their links.
 * - The result is in declaration order.
 */

#include "export/material/model.h"

namespace bx::material {

/** Syncs every node of `tree` whose type has a static declaration. Group nodes, group
 * input and output nodes, scripts, reroutes and unknown types keep their sockets. */
void sync_sockets(Tree &tree);

/** Removes links to or from socket `identifier` of node `node` (`output` side or not). */
void remove_links(Tree &tree, int node, bool output, std::string_view identifier);

/** The base type of a socket type, for deciding whether a stored value survives:
 * "NodeSocketFloatFactor" and "NodeSocketFloat" are both "Float". */
std::string_view socket_base_type(std::string_view idname);

} // namespace bx::material
