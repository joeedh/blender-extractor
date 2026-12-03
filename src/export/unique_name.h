#pragma once

/** \file
 * Names made unique the way Blender makes the name of a new item unique among its
 * siblings (modifiers, bone collections): a taken "Name" becomes "Name.001",
 * "Name.002"... A name that already ends in ".NNN" is numbered from its stem.
 */

#include "litestl/util/string.h"

#include <cstdio>
#include <string_view>

namespace bx::exporter {

/** `taken(name)` says whether a name is in use. */
template <typename Taken> util::string unique_name(std::string_view base, Taken taken)
{
  char buf[160];
  snprintf(buf, sizeof(buf), "%.*s", int(base.size()), base.data());
  if (!taken(std::string_view(buf))) {
    return util::string(buf);
  }
  std::string_view stem = base;
  const size_t dot = base.rfind('.');
  if (dot != std::string_view::npos && dot + 1 < base.size()) {
    bool digits = true;
    for (size_t i = dot + 1; i < base.size(); i++) {
      digits = digits && base[i] >= '0' && base[i] <= '9';
    }
    if (digits) {
      stem = base.substr(0, dot);
    }
  }
  for (int n = 1; n < 100000; n++) {
    snprintf(buf, sizeof(buf), "%.*s.%03d", int(stem.size()), stem.data(), n);
    if (!taken(std::string_view(buf))) {
      break;
    }
  }
  return util::string(buf);
}

} // namespace bx::exporter
