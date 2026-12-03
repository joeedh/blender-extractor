#include "fileio/file_bytes.h"

#include <cstdio>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace bx {

#ifndef WASM

static FILE *open_utf8(const char *path, bool write = false)
{
#ifdef _WIN32
  /* fopen() takes the ANSI code page on Windows; convert so non-ASCII paths work. */
  const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
  if (n <= 0) {
    return nullptr;
  }
  wchar_t stack_buf[512];
  wchar_t *wpath = n <= 512 ? stack_buf
                            : static_cast<wchar_t *>(litestl::alloc::alloc(
                                  "bx::open_utf8", sizeof(wchar_t) * size_t(n)));
  MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, n);
  FILE *f = _wfopen(wpath, write ? L"wb" : L"rb");
  if (wpath != stack_buf) {
    litestl::alloc::release(wpath);
  }
  return f;
#else
  return fopen(path, write ? "wb" : "rb");
#endif
}

FILE *open_for_writing(const char *path)
{
  return open_utf8(path, true);
}

static int64_t file_size(FILE *f)
{
#ifdef _WIN32
  if (_fseeki64(f, 0, SEEK_END) != 0) {
    return -1;
  }
  const int64_t size = _ftelli64(f);
  _fseeki64(f, 0, SEEK_SET);
#else
  if (fseeko(f, 0, SEEK_END) != 0) {
    return -1;
  }
  const int64_t size = int64_t(ftello(f));
  fseeko(f, 0, SEEK_SET);
#endif
  return size;
}

Result<ByteBuffer> read_file(const char *path)
{
  FILE *f = open_utf8(path);
  if (!f) {
    return Status::error(ErrorCode::Io, "cannot open '%s'", path);
  }
  const int64_t size = file_size(f);
  if (size < 0) {
    fclose(f);
    return Status::error(ErrorCode::Io, "cannot determine the size of '%s'", path);
  }
  Result<ByteBuffer> allocated = ByteBuffer::allocate(uint64_t(size));
  if (!allocated.is_ok()) {
    fclose(f);
    return allocated.status();
  }
  ByteBuffer buf = allocated.take();
  const size_t got = size ? fread(buf.data(), 1, buf.size(), f) : 0;
  fclose(f);
  if (got != buf.size()) {
    return Status::error(ErrorCode::Io,
                         "short read on '%s' (%llu of %llu bytes)",
                         path,
                         (unsigned long long)got,
                         (unsigned long long)size);
  }
  return buf;
}

Result<BlendBytes> load_blend_file(const char *path)
{
  Result<ByteBuffer> raw = read_file(path);
  if (!raw.is_ok()) {
    return raw.status();
  }
  return load_blend_bytes(raw.take());
}

#endif /* !WASM */

Result<BlendBytes> load_blend_bytes(ByteBuffer &&stored)
{
  BlendBytes out;
  out.stored_size = stored.size();
  out.compression = detect_compression(stored.span());
  if (out.compression == Compression::None) {
    out.bytes = std::move(stored);
    return out;
  }

  Result<ByteBuffer> inflated = decompress(stored.span(), out.compression);
  if (!inflated.is_ok()) {
    return inflated.status();
  }
  /* Free the compressed copy before returning, to keep peak memory down. */
  stored = ByteBuffer();
  out.bytes = inflated.take();
  return out;
}

} // namespace bx
