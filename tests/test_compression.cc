/* Unit tests for fileio/compression: gzip and zstd streams shaped like Blender's. */

#include "data/compression_vectors.h"
#include "fileio/compression.h"
#include "fileio/file_bytes.h"

#include "litestl/tests/test_util.h"

#include <cstring>
#include <tuple>

using namespace bx;

test_init;

static std::span<const uint8_t> sp(const uint8_t *data, size_t size)
{
  return {data, size};
}
#define SPAN(arr) sp(arr, sizeof(arr))

static bool equals_payload(const ByteBuffer &buf)
{
  return buf.size() == sizeof(vec_payload) &&
         memcmp(buf.data(), vec_payload, sizeof(vec_payload)) == 0;
}

static void test_detect()
{
  test_assert(detect_compression(SPAN(vec_payload)) == Compression::None);
  test_assert(detect_compression(SPAN(vec_gzip_plain)) == Compression::Gzip);
  test_assert(detect_compression(SPAN(vec_zstd_frames)) == Compression::Zstd);
  test_assert(detect_compression(SPAN(vec_zstd_streamed)) == Compression::Zstd);
  test_assert(detect_compression(sp(vec_payload, 2)) == Compression::None);

  /* A stream that opens with a skippable frame is still zstd. */
  const uint8_t skippable[] = {0x5E, 0x2A, 0x4D, 0x18, 0, 0, 0, 0};
  test_assert(detect_compression(SPAN(skippable)) == Compression::Zstd);
}

static void test_crc32()
{
  const char *s = "123456789";
  test_assert(crc32(sp(reinterpret_cast<const uint8_t *>(s), 9)) == 0xCBF43926u);
}

static void test_inflate_ok()
{
  for (auto [data, size, kind] :
       {
           std::tuple{vec_gzip_plain, sizeof(vec_gzip_plain), Compression::Gzip},
           std::tuple{vec_gzip_named, sizeof(vec_gzip_named), Compression::Gzip},
           std::tuple{vec_zstd_frames, sizeof(vec_zstd_frames), Compression::Zstd},
           std::tuple{vec_zstd_streamed, sizeof(vec_zstd_streamed), Compression::Zstd},
       })
  {
    Result<ByteBuffer> out = decompress(sp(data, size), kind);
    test_assert(out.is_ok());
    if (out.is_ok()) {
      test_assert(equals_payload(out.value()));
    }
  }
}

static ByteBuffer copy_of(const uint8_t *data, size_t size)
{
  ByteBuffer buf(size);
  memcpy(buf.data(), data, size);
  return buf;
}

static void test_inflate_errors()
{
  /* Flip one payload bit: the gzip CRC check must catch it. */
  ByteBuffer bad = copy_of(vec_gzip_plain, sizeof(vec_gzip_plain));
  bad.data()[40] ^= 0x01;
  Result<ByteBuffer> r1 = decompress(bad.span(), Compression::Gzip);
  test_assert(!r1.is_ok());
  test_assert(r1.status().code() == ErrorCode::Format);

  Result<ByteBuffer> r2 = decompress(sp(vec_gzip_plain, 12), Compression::Gzip);
  test_assert(!r2.is_ok());

  Result<ByteBuffer> r3 = decompress(sp(vec_zstd_frames, 100), Compression::Zstd);
  test_assert(!r3.is_ok());

  Result<ByteBuffer> r4 = decompress(sp(vec_zstd_streamed, 100), Compression::Zstd);
  test_assert(!r4.is_ok());

  Result<ByteBuffer> r5 = decompress(SPAN(vec_payload), Compression::None);
  test_assert(!r5.is_ok());
  test_assert(r5.status().code() == ErrorCode::Usage);
}

static void test_load_blend_bytes()
{
  Result<BlendBytes> plain = load_blend_bytes(copy_of(vec_payload, sizeof(vec_payload)));
  test_assert(plain.is_ok() && plain->compression == Compression::None);
  test_assert(plain.is_ok() && equals_payload(plain->bytes));

  Result<BlendBytes> z =
      load_blend_bytes(copy_of(vec_zstd_frames, sizeof(vec_zstd_frames)));
  test_assert(z.is_ok() && z->compression == Compression::Zstd);
  test_assert(z.is_ok() && z->stored_size == sizeof(vec_zstd_frames));
  test_assert(z.is_ok() && equals_payload(z->bytes));
}

int main()
{
  test_detect();
  test_crc32();
  test_inflate_ok();
  test_inflate_errors();
  test_load_blend_bytes();
  return test_end();
}
