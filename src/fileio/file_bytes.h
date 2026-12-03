#pragma once

/** \file
 * Loading a .blend file into memory, decompressing it if needed. Native builds only:
 * the wasm build receives bytes from JavaScript and calls load_blend_bytes() directly.
 */

#include "base/byte_buffer.h"
#include "base/status.h"
#include "fileio/compression.h"

#include <cstdio>

namespace bx {

/** The uncompressed bytes of a .blend file and how they were stored. */
struct BlendBytes {
  ByteBuffer bytes;
  Compression compression = Compression::None;
  uint64_t stored_size = 0; ///< size of the file as stored, before decompression
};

#ifndef WASM
/** Reads a whole file. `path` is UTF-8 on every platform. */
Result<ByteBuffer> read_file(const char *path);

/** Opens `path` (UTF-8) for writing in binary mode, truncating it. Null on failure. */
FILE *open_for_writing(const char *path);

/** read_file() followed by load_blend_bytes(). */
Result<BlendBytes> load_blend_file(const char *path);
#endif

/** Takes ownership of `stored`, inflating it if it is gzip or zstd. */
Result<BlendBytes> load_blend_bytes(ByteBuffer &&stored);

} // namespace bx
