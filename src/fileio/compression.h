#pragma once

/** \file
 * Whole-buffer decompression of .blend files.
 *
 * Blender up to 2.93 compresses with gzip; 3.0 and later with zstd, written as
 * independent frames followed by a seek-table skippable frame. Both are inflated into
 * one contiguous buffer: random access into compressed data is deliberately not
 * supported yet.
 */

#include "base/byte_buffer.h"
#include "base/status.h"

#include <cstdint>
#include <span>

namespace bx {

enum class Compression : uint8_t { None, Gzip, Zstd };

/** Name for diagnostics and `blendex info`: "none", "gzip" or "zstd". */
const char *compression_name(Compression kind);

/** Recognises gzip and zstd magic (including a leading zstd skippable frame). */
Compression detect_compression(std::span<const uint8_t> bytes);

/**
 * Inflates gzip or zstd data into a new buffer. `kind` must not be Compression::None.
 * Fails with ErrorCode::Format on corrupt input (including a gzip CRC mismatch) and
 * ErrorCode::Unsupported for outputs of 4 GiB or more (blendex reads whole files into
 * memory).
 */
Result<ByteBuffer> decompress(std::span<const uint8_t> input, Compression kind);

/** CRC-32 (IEEE 802.3, as used by gzip) of `bytes`. */
uint32_t crc32(std::span<const uint8_t> bytes);

} // namespace bx
