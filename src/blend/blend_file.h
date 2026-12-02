#pragma once

/** \file
 * An opened .blend file: its bytes, header, block index and SDNA.
 *
 * Opening is cheap and decodes nothing beyond the block headers, the SDNA and the
 * `GLOB` block's version fields. Struct contents are read on demand through views
 * (milestone 3).
 */

#include "base/status.h"
#include "fileio/endian_reader.h"
#include "fileio/file_bytes.h"
#include "format/blocks.h"
#include "format/header.h"
#include "format/sdna.h"

#include <optional>
#include <string_view>

namespace bx {

/** Version fields of the `GLOB` block (FileGlobal). Missing fields stay -1. */
struct FileGlobalInfo {
  int subversion = -1;
  int min_version = -1;
  int min_subversion = -1;
  /** Git hash of the Blender build, or empty. Points into the file's bytes. */
  std::string_view build_hash;
};

class BlendFile {
public:
#ifndef WASM
  /** Reads, decompresses and indexes the file at `path` (UTF-8). */
  static Result<BlendFile> open(const char *path);
#endif
  /** Indexes bytes that were already loaded (and decompressed) by the caller. */
  static Result<BlendFile> from_bytes(BlendBytes &&bytes);

  const FileHeader &header() const
  {
    return header_;
  }
  const EndianReader &reader() const
  {
    return reader_;
  }
  const BlockList &blocks() const
  {
    return blocks_;
  }
  const Sdna &sdna() const
  {
    return sdna_;
  }
  const FileGlobalInfo &global() const
  {
    return global_;
  }
  Compression compression() const
  {
    return bytes_.compression;
  }
  uint64_t stored_size() const
  {
    return bytes_.stored_size;
  }
  size_t size() const
  {
    return bytes_.bytes.size();
  }

  /** Indices of every ID block, local and linked, in file order. */
  const util::Vector<int32_t, 4> &id_blocks() const
  {
    return id_blocks_;
  }

  /** Name of the struct stored in `block` ("Mesh", "ID", ...), or "" if out of range. */
  std::string_view block_struct_name(const BlockInfo &block) const;

  /**
   * The full ID name of an ID block, including its two-character code prefix
   * ("MECube"). Empty if the block is not an ID or the name cannot be read.
   */
  std::string_view id_name(const BlockInfo &block) const;

  /**
   * The ID type code of an ID block, taken from its name. It differs from the block code
   * for link placeholders (block `ID`, name "OBRig" -> `OB`) and screens (block `SN`,
   * name "SRLayout" -> `SR`). Falls back to the block code if the name is unreadable.
   */
  BlockCode id_code(const BlockInfo &block) const;

  /** Library file path of an `LI` block, as stored ("//rig.blend"), or "". */
  std::string_view library_path(const BlockInfo &block) const;

  /** Blocks whose SDNA index is outside the struct table. Zero in valid files. */
  int bad_sdna_index_count() const
  {
    return bad_sdna_indices_;
  }

private:
  Status index();
  /** Reads a char-array member of `struct_index` at `base` as a NUL-terminated view. */
  std::string_view read_char_array(int64_t base, const Member &m) const;

  BlendBytes bytes_;
  FileHeader header_;
  EndianReader reader_;
  BlockList blocks_;
  Sdna sdna_;
  FileGlobalInfo global_;
  util::Vector<int32_t, 4> id_blocks_;
  int bad_sdna_indices_ = 0;

  /* Cached layout facts for names. Copies, not pointers: Sdna's member storage moves
   * with the Sdna (small vectors keep their elements inline). */
  int id_struct_ = -1;
  std::optional<Member> id_name_member_;
  std::optional<Member> library_name_member_;
};

} // namespace bx
