#pragma once

/** \file
 * The block index: one linear pass over the block headers (BHeads) of a file.
 *
 * Each block is a header followed by `length` bytes holding `count` structs of SDNA
 * type `sdna_index`. Codes are four characters: `DATA`, `GLOB`, `DNA1`, `REND`, `TEST`,
 * `USER`, `ENDB`, or a two-character ID code padded with zero bytes (`ME\0\0`).
 *
 * Ownership: a DATA block belongs to the ID block that heads its contiguous run. ID
 * blocks that follow an `LI` (Library) block belong to that library; they are link
 * placeholders (code `ID`), or packed linked IDs in 5.x files.
 */

#include "base/status.h"
#include "format/header.h"

#include "litestl/util/vector.h"

#include <cstdint>

namespace bx {

/** A block code: four raw bytes, compared as written in the file. */
struct BlockCode {
  char c[4] = {0, 0, 0, 0};

  static constexpr BlockCode make(const char (&s)[5])
  {
    return BlockCode{{s[0], s[1], s[2], s[3]}};
  }
  static constexpr BlockCode id(char a, char b)
  {
    return BlockCode{{a, b, 0, 0}};
  }

  bool operator==(const BlockCode &o) const
  {
    return c[0] == o.c[0] && c[1] == o.c[1] && c[2] == o.c[2] && c[3] == o.c[3];
  }
  bool operator!=(const BlockCode &o) const
  {
    return !(*this == o);
  }

  /** ID blocks have a two-character code followed by two zero bytes. */
  bool is_id() const
  {
    return c[0] != 0 && c[2] == 0 && c[3] == 0;
  }

  /** Writes the printable code (two or four characters) into `out`, NUL-terminated. */
  void to_string(char out[5]) const;
};

namespace codes {
inline constexpr BlockCode DATA = BlockCode::make("DATA");
inline constexpr BlockCode GLOB = BlockCode::make("GLOB");
inline constexpr BlockCode DNA1 = BlockCode::make("DNA1");
inline constexpr BlockCode REND = BlockCode::make("REND");
inline constexpr BlockCode TEST = BlockCode::make("TEST");
inline constexpr BlockCode USER = BlockCode::make("USER");
inline constexpr BlockCode ENDB = BlockCode::make("ENDB");
inline constexpr BlockCode LI = BlockCode::id('L', 'I');
/** Link placeholder: an ID linked from a library, holding only an `ID` struct. */
inline constexpr BlockCode ID = BlockCode::id('I', 'D');
/** Screens (bScreen) are still written with this legacy code; their names start "SR". */
inline constexpr BlockCode SN = BlockCode::id('S', 'N');
} // namespace codes

/**
 * The struct name usually stored under an ID code ("OB" -> "Object"), for codes whose
 * blocks carry no struct of their own (link placeholders). Returns "" for unknown codes.
 * Files may use older struct names (e.g. "Lamp" for "LA").
 */
const char *id_code_struct_name(BlockCode code);

struct BlockInfo {
  BlockCode code;
  int32_t sdna_index = 0;
  int64_t count = 0;
  int64_t length = 0;
  /** The pointer value this block had when written (a stable id in 5.0+ files). */
  uint64_t old = 0;
  /** Offset of the block's payload (just after its header) in the file. */
  int64_t offset = 0;
  /** For DATA blocks: index of the owning ID block, or -1. */
  int32_t owner = -1;
  /** For ID blocks after an `LI` block: index of that library block, or -1. */
  int32_t library = -1;
};

using BlockList = util::Vector<BlockInfo, 4>;

/**
 * Scans every block header from just after the file header to `ENDB` (or the end of the
 * data). Payloads are not decoded. Fails with ErrorCode::Format on a truncated block or
 * a negative length.
 */
Result<BlockList> scan_blocks(const FileHeader &header, const EndianReader &reader);

} // namespace bx
