#pragma once

/** \file
 * The `info` document (`blendex info`, and `info()` in the TypeScript API): the file's
 * version, header, block and DNA counts, and its IDs by type. Decodes no data block.
 */

#include "blend/blend_file.h"
#include "value/json_writer.h"

#include <string_view>

namespace bx {

/** Writes the info object. `file_label` is the path or name to report; ID name lists
 * longer than `max_items` are cut short and marked as elided. */
void write_info(JsonWriter &w,
                const BlendFile &f,
                std::string_view file_label,
                int max_items);

} // namespace bx
