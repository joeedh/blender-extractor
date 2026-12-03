#pragma once

/** \file
 * Node settings: where each setting of a node type is stored (`custom1`, a bit of
 * `custom2`, a member of the node's storage struct, the node's ID), read into the model
 * by its Python name.
 *
 * The table covers the corpus's node types and the legacy forms Blender converts on load
 * (MixRGB, Musgrave). A type with no settings in Blender 5.3 needs no entry.
 */

#include "export/material/model.h"

namespace bx::material {

/** True when blendex knows every setting of node type `idname`. */
bool knows_settings(std::string_view idname);

/** Reads the settings of stored node `bnode` (of type `node.idname`) into
 * `node.settings`. Color ramps and curve mappings go into `tree`. */
void read_settings(const BlendFile &f, const StructView &bnode, Node &node, Tree &tree);

/** The setting `name` of `node`, or nullptr. */
Value *find_setting(Node &node, std::string_view name);
const Value *find_setting(const Node &node, std::string_view name);

/** Sets (or adds) setting `name`. */
void set_setting(Node &node, std::string_view name, Value value);

/** Removes setting `name`, if present. */
void remove_setting(Node &node, std::string_view name);

/** Gives a node the default settings of its type in Blender 5.3, as a node added on load
 * gets them. */
void default_settings(Node &node);

} // namespace bx::material
