#pragma once

/** \file
 * CustomData layer types (`CustomDataLayer.type`).
 *
 * The type numbers are a C enum compiled into Blender, not part of the SDNA, and some
 * numbers have meant different things over time (20, 22, 24, 45, 46). A layer's type is
 * therefore resolved from three facts: the number, the file's Blender version, and the
 * struct name of the layer's data block. The struct name decides whenever the block is
 * typed. Raw (untyped) blocks fall back to the version range.
 *
 * Builds from outside mainline can add types of their own (a 3.3 build with type 52
 * stored as MIntProperty is in the test corpus). Those resolve to nothing and are
 * reported as unsupported, never guessed.
 */

#include "format/sdna.h"

#include <string_view>

namespace bx {

struct CdTypeInfo {
  int type;
  /** Blender's enum name without the `CD_` prefix, e.g. "MLOOPUV", "PROP_FLOAT3". */
  const char *name;
  /** File versions (Blender version x 100) during which this meaning was current. */
  int min_version;
  int max_version;
  /** The struct each element is written as, or "" when the data is written raw. */
  const char *struct_name;
  /** For raw data: the element's primitive type and component count. */
  Prim raw_prim;
  int raw_components;
};

/**
 * The meaning of layer type `type` in a file of `file_version` whose data block has the
 * struct name `block_struct` ("" for a raw block). nullptr if no known meaning fits.
 */
const CdTypeInfo *
cd_type_lookup(int type, int file_version, std::string_view block_struct);

/**
 * The meaning of `type` in a file of `file_version`, for a layer whose data is null (so
 * no struct name can confirm it). The first entry whose version range fits, or nullptr.
 */
const CdTypeInfo *cd_type_for_version(int type, int file_version);

} // namespace bx
