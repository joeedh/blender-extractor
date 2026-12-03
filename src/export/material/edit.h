#pragma once

/** \file
 * Editing a tree the way Blender's load-time changes do: adding nodes and links, finding
 * sockets and the links into them, renaming sockets.
 */

#include "export/material/model.h"

namespace bx::material {

/**
 * Adds a node of type `idname` at (x, y): named after its type and made unique in the
 * tree ("Math", "Math.001"), with the type's default width, sockets and settings.
 * Returns its index.
 */
int add_node(Tree &tree, std::string_view idname, float x, float y);

/** The input or output socket of `node` with `identifier`, or nullptr. */
Socket *input(Node &node, std::string_view identifier);
Socket *output(Node &node, std::string_view identifier);

/** Adds a link. */
void add_link(Tree &tree,
              int from,
              std::string_view from_socket,
              int to,
              std::string_view to_socket);

/** The link input `identifier` of `node` has as Blender's versioning sees it (the
 * socket's `link` pointer, see `Link::socket_ptr`), or -1. */
int link_into(const Tree &tree, int node, std::string_view identifier);

/** The first link of the link list into input `identifier` of `node`, or -1. For code
 * that walks the link list rather than asking the socket. */
int any_link_into(const Tree &tree, int node, std::string_view identifier);

/** Removes link `index` (nothing for -1). Like Blender, this clears the target socket's
 * `link` pointer even when it named another link. */
void remove_link(Tree &tree, int index);

/** True when any link leaves output `identifier` of `node`. */
bool output_used(const Tree &tree, int node, std::string_view identifier);

/** Renames an input or output socket's identifier (and name), and the links to it. */
void rename_socket(Tree &tree,
                   int node,
                   bool output,
                   std::string_view old_identifier,
                   std::string_view new_identifier,
                   std::string_view new_name);

/** Sets a float socket value (of a Float socket), or the first components of a vector. */
void set_float(Socket &s, float v);
void set_floats(Socket &s, const float *v, int n);

/** Whether an output node is its tree's active output (`is_active_output`). */
bool is_active_output(const Node &node);
void set_active_output(Node &node, bool active);

/** Adds a warning. */
void warn(util::Vector<Warning, 1> &w, const char *code, const char *fmt, ...);

} // namespace bx::material
