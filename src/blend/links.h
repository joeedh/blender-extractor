#pragma once

/** \file
 * The linked IDs Blender loads for a file: the main file's link placeholders, followed
 * into their libraries, and every ID those point to, recursively, across libraries
 * (docs/plans/m11-libraries.md, "ID closure").
 */

#include "blend/libraries.h"

namespace bx {

struct LinkedId {
  int entry = -1;     ///< the library's entry in the set
  int32_t block = -1; ///< the ID block in that library's file
};

struct LinkClosure {
  /** In breadth-first order, each once. */
  util::Vector<LinkedId, 16> ids;
  /** Entries the walk tried to follow a link into, in first-seen order: the libraries
   * the file needs, whatever their state. */
  util::Vector<int, 8> libraries;
};

/** Walks the closure, opening libraries as it goes. */
void collect_linked(Libraries &libs, LinkClosure &out);

/** The libraries to report (`$libraries`, an export's `libraries`): those the closure
 * needs or, with following off, the main file's own. */
void reported_libraries(Libraries &libs, util::Vector<int, 8> &out);

} // namespace bx
