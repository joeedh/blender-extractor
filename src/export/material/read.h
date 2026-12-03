#pragma once

/** \file
 * Reading a shader node tree as stored: nodes, sockets with their values, settings and
 * links, before any of the changes Blender makes on load.
 */

#include "export/material/decls.h"
#include "export/material/model.h"

namespace bx::material {

/** The file version as one number: 282007 for 2.82, subversion 7. */
int file_version(const BlendFile &f);

/** True when the file is older than `version`.`subversion`. */
bool before(const BlendFile &f, int version, int subversion);

/** Reads the `bNodeTree` `ntree` into `out`. */
void read_tree(const BlendFile &f, const StructView &ntree, Tree &out);

/** Reads a stored socket's value (its `default_value`), typed by the socket type. */
SocketValue read_socket_value(const BlendFile &f, const StructView &sock);

/** A value struct's `min` and `max`, where it has them (float, int, vector). */
struct ValueRange {
  bool found = false;
  float min = 0, max = 0;
};

/** Reads the value that pointer member `member` of `owner` points to, as the value of a
 * `socket_idname` socket, and its range into `range` when that is not null. */
SocketValue read_value_member(const BlendFile &f,
                              const StructView &owner,
                              std::string_view member,
                              std::string_view socket_idname,
                              ValueRange *range);

/** A socket value from the declaration table. */
SocketValue to_socket_value(const DeclValue &d);

} // namespace bx::material
