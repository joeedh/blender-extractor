#pragma once

/** \file
 * Reading ID properties (custom properties, and the settings add-ons such as Cycles keep
 * there: `material.cycles.displacement_method`).
 */

#include "blend/view.h"

#include <optional>
#include <string_view>

namespace bx::exporter {

/** The ID's property group (`ID.properties`), or an invalid view. `id_owner` is a view of
 * the ID block, whose first member is the `ID`. */
StructView id_properties(const BlendFile &f, const StructView &id_owner);

/** The child property `name` of group property `group`, or an invalid view. */
StructView
idprop_child(const BlendFile &f, const StructView &group, std::string_view name);

/** Follows `path` from the ID's property group: `{"cycles", "displacement_method"}`. */
StructView idprop_path(const BlendFile &f,
                       const StructView &id_owner,
                       std::initializer_list<std::string_view> path);

/** An integer or boolean property's value; nothing for other types or an invalid view. */
std::optional<int64_t> idprop_int(const StructView &prop);

/** A string property's value, or "". */
std::string_view idprop_string(const BlendFile &f, const StructView &prop);

} // namespace bx::exporter
