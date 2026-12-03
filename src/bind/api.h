#pragma once

/** \file
 * The TypeScript API's C++ side, bound with litestl's binding system and compiled to wasm
 * (docs/typescript.md, docs/plans/m7-wasm.md).
 *
 * Everything is under `blendex::`, so the generated TypeScript lands in `blendex/`.
 * Output never comes back as one string: each call writes its document to an `Output`
 * that JavaScript implements, a chunk at a time, so large exports fit in wasm memory.
 */

#include "base/byte_buffer.h"
#include "blend/blend_file.h"
#include "blend/libraries.h"

#include "litestl/binding/binding.h"
#include "litestl/binding/manager.h"
#include "litestl/util/string.h"

#include <cstdint>
#include <span>

namespace blendex {

namespace util = litestl::util;
namespace types = litestl::binding::types;

/**
 * Bytes JavaScript fills before opening a file. `data()` is their address in wasm
 * memory, which JS wraps in a `Uint8Array` and fills; `open()` then takes the bytes.
 */
class InputBuffer {
public:
  explicit InputBuffer(uint32_t size);

  /** The bytes' address, or 0 if they could not be allocated (or were taken). */
  void *data();
  uint32_t size() const;

  bx::ByteBuffer take();

  static const types::Struct<InputBuffer> *defineBindings();

private:
  bx::ByteBuffer bytes_;
};

/**
 * An interface JavaScript implements to receive a document. `text` gets JSON in chunks
 * of about 1 MiB; `binary` gets buffer-mode bytes (docs/output-format.md). Never called
 * from C++ directly: the methods are descriptors for foreign dispatch.
 */
struct Output {
  void text(std::span<const uint8_t> bytes) const;
  void binary(std::span<const uint8_t> bytes) const;

  static const types::Struct<Output> *defineBindings();
};

/**
 * An opened .blend file. Each method writes one document to the JS `Output` whose
 * foreign handle is `out` and returns true, or returns false and sets lastError(). The
 * handle's count is released either way.
 */
class Blend {
public:
  explicit Blend(bx::BlendFile &&file, const util::string &name);

  /** The `info` document (`blendex info`). */
  bool info(uint32_t out, bool pretty, int32_t maxItems);
  /** A query result (`blendex query`, docs/query.md). */
  bool query(uint32_t out,
             const util::string &expr,
             int32_t depth,
             int32_t maxItems,
             bool full,
             bool pretty);
  /**
   * An `export` document: `kind` is "mesh", "object", "armature" or "material". `names`
   * holds ID names separated by NUL characters; empty exports every ID of the kind. For
   * meshes, `maxItems` < 0 writes every value, and with `buffers` bulk arrays go to
   * `Output.binary` and the JSON refers to them by offset. `allNormals` writes
   * `corner_normals` for every mesh with faces, not only those with custom normals.
   * `linked` adds the IDs Blender would load from the provided libraries.
   */
  bool exportData(uint32_t out,
                  const util::string &kind,
                  const util::string &names,
                  int32_t maxItems,
                  bool pretty,
                  bool buffers,
                  bool allNormals,
                  bool linked);

  /**
   * The library files the file needs that have been neither provided nor refused, as a
   * JSON array of resolved paths (`//` resolved against the name given to `open`).
   * Providing a library can make it need further ones, so ask again after providing.
   */
  util::string libraryRequests();
  /** Takes the bytes in `input` (raw, gzip or zstd) as the library at `path`. */
  void provideLibrary(const util::string &path, InputBuffer &input);
  /** Marks the library at `path` as missing: it is not requested again. */
  void refuseLibrary(const util::string &path);

  static const types::Struct<Blend> *defineBindings();

private:
  bx::BlendFile file_;
  util::string name_;
  bx::ProvidedLoader loader_;
  /* Declared last: it borrows file_ and loader_, and detaches from file_ when destroyed.
   */
  bx::Libraries libs_;
};

/** Opens the bytes in `input` (raw, gzip or zstd), taking them. Null on failure, with
 * the reason in lastError(). The caller owns the result. */
Blend *open(InputBuffer &input, const util::string &name);

/** The last failure as error JSON (`{"error", "message", "offset"}`), or empty. */
util::string lastError();

/** The manager holding every binding above (built on first use). */
litestl::binding::BindingManager *manager();

} // namespace blendex
