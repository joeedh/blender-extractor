#pragma once

/** \file
 * Old ("static") and current names of DNA structs and members.
 *
 * Files store the old names (`Mesh.totvert`, struct `Lamp`) even when written by a
 * Blender that calls them `verts_num` and `Light`. These lookups accept either name. The
 * file's own name always wins: a 5.x file has a struct literally named `Strip` (today's
 * StripData), and looking up "Strip" finds that one.
 */

#include "format/sdna.h"

#include <string_view>

namespace bx {

/** The current name of a stored struct name, or `stored` itself. */
std::string_view current_struct_name(std::string_view stored);

/** The current name of a member of a struct with the given stored name, or `member`. */
std::string_view current_member_name(std::string_view struct_stored,
                                     std::string_view member);

/** Finds a struct by its stored name, else by its current name. -1 if neither exists. */
int find_struct_any(const Sdna &sdna, std::string_view name);

/** Finds a member by its stored name, else by its current name. */
const Member *find_member_any(const Sdna &sdna, int struct_index, std::string_view id);

} // namespace bx
