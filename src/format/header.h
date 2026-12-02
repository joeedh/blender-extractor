#pragma once

/** \file
 * The .blend file header.
 *
 * - Legacy, 12 bytes: `BLENDER` + pointer size (`_` = 4, `-` = 8) + endianness
 *   (`v` = little, `V` = big) + 3 version digits, e.g. `BLENDER-v280`.
 * - New (Blender 5.0+ by default), 17 bytes: `BLENDER` + 2-digit header size (`17`) +
 *   `-` + 2-digit format version (`01`) + `v` + 4 version digits, e.g.
 *   `BLENDER17-01v0500`. Always 8-byte pointers, little-endian, LargeBHead8.
 */

#include "base/status.h"
#include "fileio/endian_reader.h"

#include <cstdint>
#include <span>

namespace bx {

/** The three block-header layouts; see format/blocks.h. */
enum class BHeadKind : uint8_t {
  BHead4,      ///< 32-bit pointers: int code, len; uint32 old; int sdna, nr
  SmallBHead8, ///< legacy 64-bit: int code, len; uint64 old; int sdna, nr
  LargeBHead8, ///< new header: int code, sdna; uint64 old; int64 len, nr
};

const char *bhead_kind_name(BHeadKind kind);

struct FileHeader {
  int pointer_size = 8;
  Endian endian = Endian::Little;
  /** Blender version times 100, e.g. 280 for 2.80 and 500 for 5.0. */
  int version = 0;
  /** 0 for the legacy header, otherwise the format version from the new header. */
  int format_version = 0;
  /** Bytes taken by the header; blocks start here. */
  int size = 12;
  BHeadKind bhead = BHeadKind::SmallBHead8;

  /** Size in bytes of one block header of this file. */
  int bhead_size() const;
};

/**
 * Decodes the header at the start of `bytes` (already decompressed). Fails with
 * ErrorCode::Format if the bytes do not start with `BLENDER`, and ErrorCode::Unsupported
 * for a recognisable but unknown header variant (for example a future format version).
 */
Result<FileHeader> parse_header(std::span<const uint8_t> bytes);

} // namespace bx
