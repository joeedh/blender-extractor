#pragma once

/** \file Words that name ID types in queries: `mesh`, `object`, ... and 2-letter codes.
 */

#include "format/blocks.h"

#include <string_view>

namespace bx::query {

/** Resolves `word` (a lower-case type name or an upper-case 2-letter code) to an ID code.
 */
bool lookup_id_type(std::string_view word, BlockCode &out);

/** The preferred query word for an ID code ("mesh" for ME), or "" if there is none. */
const char *id_type_word(BlockCode code);

} // namespace bx::query
