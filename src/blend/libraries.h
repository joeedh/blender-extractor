#pragma once

/** \file
 * Following linked IDs into the library files that hold their data
 * (docs/plans/m11-libraries.md).
 *
 * A `Libraries` set borrows the main file and opens library files lazily, through a
 * `LibraryLoader`, the first time something follows a link into them. Each opened file is
 * attached to the set, so code holding only a `BlendFile` can still label references
 * with the library they live in (`library_label`, `file_label`).
 */

#include "blend/blend_file.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <string_view>

namespace bx {

/** Opens a library file by its key (a normalized absolute path). */
class LibraryLoader {
public:
  virtual ~LibraryLoader() = default;
  /** The opened file. An `Io` error means the file is not there (`missing`); any other
   * error makes the library `failed`. */
  virtual Result<BlendFile> load(std::string_view key) = 0;
};

#ifndef WASM
/** Reads library files from disk. */
class DiskLoader : public LibraryLoader {
public:
  Result<BlendFile> load(std::string_view key) override;
};
#endif

/**
 * Library files handed over ahead of time (the TypeScript API, tests). A key that was
 * not provided is missing, and is recorded as a request, so the caller can fetch it and
 * try again.
 */
class ProvidedLoader : public LibraryLoader {
public:
  /** Takes `bytes` (raw, gzip or zstd) for `key`. */
  void provide(std::string_view key, ByteBuffer &&bytes);
  /** Records that `key` will not be provided: it stays missing and is not requested. */
  void refuse(std::string_view key);
  Result<BlendFile> load(std::string_view key) override;

  /** Keys asked for but neither provided nor refused, each once. */
  const util::Vector<util::string, 4> &requests() const
  {
    return requests_;
  }
  void clear_requests()
  {
    requests_.clear();
  }

private:
  struct Provided {
    util::string key;
    ByteBuffer bytes;
    bool refused = false;
  };
  util::Vector<Provided, 4> files_;
  util::Vector<util::string, 4> requests_;
};

enum class LibraryState : uint8_t {
  Unopened,  ///< not needed yet
  Open,      ///< `file` is valid
  Missing,   ///< the loader has no such file
  Failed,    ///< the file is there but did not open, or its path is invalid
  NotOpened, ///< the set has no loader (following is off)
};

/** Short lowercase word for a state: "open", "missing", ... */
const char *library_state_name(LibraryState s);

struct LibraryEntry {
  /** Normalized absolute path; for a path that could not be resolved, the stored one. */
  util::string key;
  /** Blender's display path, relative to the main file (see `Libraries::label`). */
  util::string label;
  LibraryState state = LibraryState::Unopened;
  /** Why the library is missing or failed. */
  util::string message;
  /** Owned for every entry but 0 (the main file). Heap-allocated, so views stay valid. */
  BlendFile *file = nullptr;
  /** Linkable ID blocks by full name ("MECube"), sorted; built when the file opens. */
  util::Vector<std::pair<std::string_view, int32_t>, 4> names;
};

/** The outcome of following a link placeholder. */
struct Followed {
  enum class Result : uint8_t {
    Found,          ///< `file` and `block` are the ID with the data
    MissingLibrary, ///< the library file is missing, failed, or not opened
    MissingId,      ///< the library has no linkable ID of that type and name
    MainFile,       ///< the library is the main file; Blender loads nothing
  };
  Result result = Result::MissingLibrary;
  int entry = -1;
  const BlendFile *file = nullptr;
  int32_t block = -1;
};

/** The `$unresolved` word for a failed follow: "missing_library", ... */
const char *followed_reason(Followed::Result r);

class Libraries {
public:
  /**
   * `main` must not move while the set exists. `main_path` is its path, for `//`
   * (absolute on the command line; in wasm, the name given to `open`). With no `loader`,
   * nothing is ever opened and every library is `not_opened`.
   */
  Libraries(BlendFile &main, std::string_view main_path, LibraryLoader *loader);
  ~Libraries();
  Libraries(const Libraries &) = delete;
  Libraries &operator=(const Libraries &) = delete;

  bool following() const
  {
    return loader_ != nullptr;
  }
  int size() const
  {
    return int(entries_.size());
  }
  const LibraryEntry &entry(int i) const
  {
    return *entries_[i];
  }
  const BlendFile &main() const
  {
    return *entries_[0]->file;
  }

  /** The entry for the library named by `li_block` of `f` (a file of this set). Adds it,
   * unopened, if it is new. */
  int entry_for(const BlendFile &f, int32_t li_block);

  /** Opens entry `e` if needed. Null unless it is (or becomes) `open`. */
  const BlendFile *open(int e);

  /** Follows the link placeholder `block` of `f` into its library. */
  Followed follow(const BlendFile &f, int32_t block);

  /**
   * Blender's display path for entry `e`: the path as the main file stores it, when the
   * main file has an `LI` block for that library; otherwise absolute paths as stored and
   * relative ones as `//` plus the path from the main file's folder, with `/`.
   */
  std::string_view label(int e) const
  {
    return std::string_view(entries_[e]->label.c_str(), entries_[e]->label.size());
  }

  /** Sets every `missing` library back to `unopened`, so the loader is asked again (after
   * JavaScript provided more files). */
  void retry_missing();

private:
  void index_names(LibraryEntry &e);

  struct Route {
    int from;
    int32_t li_block;
    int entry;
  };
  util::Vector<LibraryEntry *, 8> entries_;
  util::Vector<Route, 16> routes_;
  LibraryLoader *loader_;
};

/**
 * The label of the library that `li_block` of `f` names. For a file of a `Libraries` set,
 * the set's label; otherwise the path as stored.
 */
std::string_view library_label(const BlendFile &f, int32_t li_block);

/** The label of `f` itself: empty for a main file, or a file opened alone. */
std::string_view file_label(const BlendFile &f);

/** The library an ID block of `f` belongs to, for references: its placeholder's library,
 * or `f`'s own label for a local ID. Empty for a local ID of the main file. */
std::string_view id_library(const BlendFile &f, int32_t block);

} // namespace bx
