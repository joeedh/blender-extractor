#include "fileio/compression.h"

#include <miniz_tinfl.h>
/* Static linking against the vendored copy, so the advanced API is safe to use. */
#define ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

#include <cstdint>
#include <cstring>

namespace bx {

const char *compression_name(Compression kind)
{
  switch (kind) {
  case Compression::None:
    return "none";
  case Compression::Gzip:
    return "gzip";
  case Compression::Zstd:
    return "zstd";
  }
  return "unknown";
}

static uint32_t read_le32(const uint8_t *p)
{
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
         (uint32_t(p[3]) << 24);
}

Compression detect_compression(std::span<const uint8_t> bytes)
{
  if (bytes.size() >= 3 && bytes[0] == 0x1f && bytes[1] == 0x8b && bytes[2] == 0x08) {
    return Compression::Gzip;
  }
  if (bytes.size() >= 4) {
    const uint32_t magic = read_le32(bytes.data());
    if (magic == ZSTD_MAGICNUMBER ||
        (magic & ZSTD_MAGIC_SKIPPABLE_MASK) == ZSTD_MAGIC_SKIPPABLE_START)
    {
      return Compression::Zstd;
    }
  }
  return Compression::None;
}

uint32_t crc32(std::span<const uint8_t> bytes)
{
  static const auto table = [] {
    struct Table {
      uint32_t v[256];
    } t;
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) {
        c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      }
      t.v[i] = c;
    }
    return t;
  }();

  uint32_t crc = 0xFFFFFFFFu;
  for (uint8_t b : bytes) {
    crc = table.v[(crc ^ b) & 0xFF] ^ (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFu;
}

/* Whole files live in memory; 4 GiB also bounds what gzip's ISIZE can describe. */
static Result<ByteBuffer> allocate_output(uint64_t size)
{
  if (size >= (uint64_t(1) << 32) || size > uint64_t(SIZE_MAX)) {
    return Status::error(ErrorCode::Unsupported,
                         "decompressed size %llu is too large",
                         (unsigned long long)size);
  }
  return ByteBuffer::allocate(size);
}

/* gzip member layout (RFC 1952): 10-byte header, optional fields selected by FLG,
 * raw deflate data, then CRC-32 and ISIZE (size mod 2^32). Blender writes a single
 * member, so ISIZE gives the exact output size for files under 4 GiB. */
static Result<ByteBuffer> gunzip(std::span<const uint8_t> in)
{
  enum { FHCRC = 2, FEXTRA = 4, FNAME = 8, FCOMMENT = 16 };

  if (in.size() < 18) {
    return Status::error(ErrorCode::Format, "gzip stream is truncated");
  }
  const uint8_t flags = in[3];
  size_t pos = 10;
  if (flags & FEXTRA) {
    if (pos + 2 > in.size()) {
      return Status::error_at(ErrorCode::Format, int64_t(pos), "truncated gzip header");
    }
    pos += 2 + (size_t(in[pos]) | (size_t(in[pos + 1]) << 8));
  }
  for (int field : {FNAME, FCOMMENT}) {
    if (flags & field) {
      while (pos < in.size() && in[pos] != 0) {
        pos++;
      }
      pos++; /* the terminating zero */
    }
  }
  if (flags & FHCRC) {
    pos += 2;
  }
  if (pos + 8 > in.size()) {
    return Status::error_at(ErrorCode::Format, int64_t(pos), "truncated gzip header");
  }

  const uint32_t expect_crc = read_le32(in.data() + in.size() - 8);
  const uint32_t expect_size = read_le32(in.data() + in.size() - 4);

  Result<ByteBuffer> alloc = allocate_output(expect_size);
  if (!alloc.is_ok()) {
    return alloc.status();
  }
  ByteBuffer out = alloc.take();

  tinfl_decompressor inflator;
  tinfl_init(&inflator);
  size_t in_len = in.size() - 8 - pos;
  size_t out_len = out.size();
  const tinfl_status status = tinfl_decompress(&inflator,
                                               in.data() + pos,
                                               &in_len,
                                               out.data(),
                                               out.data(),
                                               &out_len,
                                               TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
  if (status != TINFL_STATUS_DONE) {
    return Status::error_at(ErrorCode::Format,
                            int64_t(pos + in_len),
                            "gzip inflate failed (tinfl status %d)",
                            int(status));
  }
  if (out_len != expect_size) {
    return Status::error(ErrorCode::Format,
                         "gzip size mismatch: header says %u, inflated %llu",
                         expect_size,
                         (unsigned long long)out_len);
  }
  if (pos + in_len + 8 != in.size()) {
    return Status::error_at(ErrorCode::Unsupported,
                            int64_t(pos + in_len),
                            "data after the first gzip member");
  }
  if (crc32(std::span<const uint8_t>(out.data(), out_len)) != expect_crc) {
    return Status::error(ErrorCode::Format, "gzip CRC mismatch");
  }
  return out;
}

static Result<ByteBuffer> unzstd(std::span<const uint8_t> in)
{
  const unsigned long long total = ZSTD_findDecompressedSize(in.data(), in.size());
  if (total == ZSTD_CONTENTSIZE_ERROR) {
    return Status::error(ErrorCode::Format, "invalid zstd stream");
  }

  if (total != ZSTD_CONTENTSIZE_UNKNOWN) {
    /* Blender's frames all record their content size, so this is the normal path. */
    Result<ByteBuffer> alloc = allocate_output(total);
    if (!alloc.is_ok()) {
      return alloc.status();
    }
    ByteBuffer out = alloc.take();
    const size_t n = ZSTD_decompress(out.data(), out.size(), in.data(), in.size());
    if (ZSTD_isError(n)) {
      return Status::error(
          ErrorCode::Format, "zstd decompression failed: %s", ZSTD_getErrorName(n));
    }
    if (n != total) {
      return Status::error(ErrorCode::Format, "zstd output size mismatch");
    }
    return out;
  }

  /* Some frame lacks a content size: stream into a buffer that doubles as needed. */
  ByteBuffer out;
  ZSTD_DCtx *dctx = ZSTD_createDCtx();
  ZSTD_inBuffer zin = {in.data(), in.size(), 0};
  size_t used = 0;
  size_t ret = 1;
  Status error;
  while (zin.pos < zin.size && error.is_ok()) {
    if (used == out.size()) {
      const uint64_t grow =
          out.size() == 0 ? uint64_t(in.size()) * 4 : uint64_t(out.size()) * 2;
      Result<ByteBuffer> bigger = allocate_output(grow);
      if (!bigger.is_ok()) {
        error = bigger.status();
        break;
      }
      if (used) {
        memcpy(bigger->data(), out.data(), used);
      }
      out = bigger.take();
    }
    ZSTD_outBuffer zout = {out.data(), out.size(), used};
    ret = ZSTD_decompressStream(dctx, &zout, &zin);
    used = zout.pos;
    if (ZSTD_isError(ret)) {
      error = Status::error_at(ErrorCode::Format,
                               int64_t(zin.pos),
                               "zstd decompression failed: %s",
                               ZSTD_getErrorName(ret));
    }
  }
  ZSTD_freeDCtx(dctx);
  if (!error.is_ok()) {
    return error;
  }
  if (ret != 0) {
    return Status::error(ErrorCode::Format, "zstd stream is truncated");
  }
  out.truncate(used);
  return out;
}

Result<ByteBuffer> decompress(std::span<const uint8_t> input, Compression kind)
{
  switch (kind) {
  case Compression::Gzip:
    return gunzip(input);
  case Compression::Zstd:
    return unzstd(input);
  case Compression::None:
    break;
  }
  return Status::error(ErrorCode::Usage, "decompress() called on uncompressed data");
}

} // namespace bx
