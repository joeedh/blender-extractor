#pragma once

/** \file
 * Library paths as Blender resolves them (docs/plans/m11-libraries.md).
 *
 * A library path is stored as written when the file was saved, usually relative to the
 * storing file: `//..\Female1.blend`. Blender makes it absolute against the file that
 * stores it, turns `\` into `/` and collapses `.` and `..`. Two paths name the same file
 * when they compare equal, ignoring case on Windows.
 */

#include "litestl/util/string.h"

#include <string_view>

namespace bx::libpath {

namespace util = litestl::util;

/**
 * Normalizes `path`: `\` becomes `/`, repeated separators and `.` segments are dropped,
 * and `..` removes the segment before it. The root (`C:/`, `/`, `//` or none) is kept.
 * False if a `..` climbs above the root.
 */
bool normalize(std::string_view path, util::string &out);

/**
 * Resolves a library path as stored (`stored`) in the file whose path is `base_file`.
 * A leading `//` means the folder of `base_file`; any other path is used as stored.
 * The result is normalized. False if a `..` climbs above the root.
 */
bool resolve(std::string_view stored, std::string_view base_file, util::string &out);

/** True if `a` and `b` (both normalized) name the same file. Paths with a drive letter
 * compare without regard to ASCII case, as Windows does. */
bool same(std::string_view a, std::string_view b);

/**
 * The `//`-relative form of the normalized path `target`, seen from the folder of the
 * normalized path `main_file`, with `/` separators: `//../Female1.blend`. If the two
 * have different roots, `target` itself.
 */
util::string relative_to(std::string_view target, std::string_view main_file);

} // namespace bx::libpath
