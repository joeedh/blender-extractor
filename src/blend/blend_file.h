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

class Libraries;

/** The outcome of resolving a stored pointer value. */
struct Resolved {
  enum class State : uint8_t {
    Null,     ///< the pointer was 0
    Found,    ///< `block` is the target
    Dangling, ///< no block has this address in scope (runtime or cross-ID pointer)
  };
  State state = State::Null;
  int32_t block = -1;
};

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

  /**
   * Resolves a pointer value stored inside data owned by ID block `owner`.
   *
   * DATA addresses are scoped to their owning ID in every file version (5.0+ files reuse
   * them across IDs, and older files do too, by address reuse), so DATA targets are only
   * searched in `owner`'s run of blocks. ID targets are unique per file. `prefer_id`
   * (the pointer's declared type is an ID struct) picks which is tried first.
   * Within one owner, the first block with a duplicated address wins, as in Blender.
   */
  Resolved resolve(uint64_t old, int32_t owner, bool prefer_id) const;

  /** True if `struct_index` is an ID type: the `ID` struct or one that starts with one.
   */
  bool is_id_struct(int struct_index) const
  {
    return struct_index >= 0 && struct_index < int(id_structs_.size()) &&
           id_structs_[struct_index];
  }

  /** The ID block that owns `block_index` (itself for an ID block), or -1. */
  int32_t owner_of(int32_t block_index) const;

  /** The library set this file belongs to (null for a file opened alone), and its entry
   * there (0 for the main file). Set by `Libraries`; the file must not move after. */
  Libraries *libraries() const
  {
    return libs_;
  }
  int library_entry() const
  {
    return lib_entry_;
  }
  void attach(Libraries *libs, int entry)
  {
    libs_ = libs;
    lib_entry_ = entry;
  }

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
  Libraries *libs_ = nullptr;
  int lib_entry_ = 0;

  /* Pointer resolution: every addressable block as (owner, old, block), sorted, so a
   * lookup is a binary search. ID blocks use owner -1: their addresses are file-wide.
   * Among equal (owner, old), the lowest block index sorts first and wins. */
  struct AddrEntry {
    int32_t owner;
    int32_t block;
    uint64_t old;
  };
  util::Vector<AddrEntry, 4> addr_index_;
  int32_t find_addr(int32_t owner, uint64_t old) const;
  util::Vector<uint8_t, 16> id_structs_;

  /* Cached layout facts for names. Copies, not pointers: Sdna's member storage moves
   * with the Sdna (small vectors keep their elements inline). */
  int id_struct_ = -1;
  std::optional<Member> id_name_member_;
  std::optional<Member> library_name_member_;
};

} // namespace bx
