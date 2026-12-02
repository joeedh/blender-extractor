#pragma once

/** ile A DNA struct's definition as JSON (shared by `blendex dna` and queries). */

#include "format/sdna.h"
#include "value/json_writer.h"

namespace bx {

/** `{"name", "size", ["computed_size"], "members": [...]}` for struct `struct_index`. */
void write_struct_schema(JsonWriter &w, const Sdna &sdna, int struct_index);

} // namespace bx
