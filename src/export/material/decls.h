#pragma once

/** \file
 * Blender 5.3's shader node declarations, from the generated `node_decls.inc`: each node
 * type's sockets with their defaults, its default width and settings, and the stored
 * numbers of enum settings.
 */

#include <cstdint>
#include <span>
#include <string_view>

namespace bx::material {

/** A default value in the table. */
struct DeclValue {
  enum class Kind : uint8_t { None, Bool, Int, Float, Floats, String };
  Kind kind = Kind::None;
  float v[4] = {0, 0, 0, 0};
  int n = 0;
  int64_t i = 0;
  const char *s = nullptr;
};

struct DeclSocket {
  const char *identifier;
  const char *name;
  const char *idname;
  DeclValue value;
};

struct DeclSetting {
  const char *name;
  DeclValue value;
};

struct NodeDecl {
  const char *idname;
  const char *name; ///< the name a new node of this type gets: "Math"
  float width;
  bool has_sockets; ///< false for groups, scripts, frames, reroutes, group input/output
  std::span<const DeclSocket> inputs;
  std::span<const DeclSocket> outputs;
  std::span<const DeclSetting> settings;
};

/** The declaration of node type `idname`, or nullptr for a type Blender 5.3 lacks. */
const NodeDecl *find_decl(std::string_view idname);

/** The default of setting `name` of a node type, or nullptr. */
const DeclValue *decl_setting(const NodeDecl &d, std::string_view name);

/** The Python word for stored value `value` of enum setting `prop` of `owner` (a node
 * idname, or "Material"), or nullptr. */
const char *enum_word(std::string_view owner, std::string_view prop, int64_t value);

/** The stored value of enum word `word`, or -1. */
int64_t enum_value(std::string_view owner, std::string_view prop, std::string_view word);

} // namespace bx::material
