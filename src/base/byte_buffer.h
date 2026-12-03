#pragma once

/** \file
 * An owned, exactly-sized byte block for whole files (often 100+ MB).
 *
 * util::Vector grows to about 1.5x the requested size and caps sizes at INT_MAX, which
 * wastes tens of megabytes per file and matters under wasm's 1 GB memory limit, so
 * whole-file buffers use this instead. Memory still comes from litestl::alloc, so the
 * leak tracker sees it.
 *
 * The constructor aborts when memory runs out, like every litestl allocation. Sizes that
 * come from untrusted input (a file's length, a declared decompressed size) go through
 * allocate(), which reports failure instead.
 */

#include "base/status.h"

#include "litestl/util/alloc.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace bx {

class ByteBuffer {
public:
  ByteBuffer() = default;

  /** Allocates `size` uninitialized bytes. */
  explicit ByteBuffer(size_t size) : size_(size)
  {
    if (size) {
      data_ = static_cast<uint8_t *>(litestl::alloc::alloc("bx::ByteBuffer", size));
    }
  }

  /** Allocates `size` uninitialized bytes, or fails with an Unsupported error when the
   * size doesn't fit in memory. */
  static Result<ByteBuffer> allocate(uint64_t size)
  {
    ByteBuffer b;
    if (size == 0) {
      return b;
    }
    void *mem = size <= uint64_t(SIZE_MAX)
                    ? litestl::alloc::tryAlloc("bx::ByteBuffer", size_t(size))
                    : nullptr;
    if (!mem) {
      return Status::error(
          ErrorCode::Unsupported, "cannot allocate %llu bytes", (unsigned long long)size);
    }
    b.data_ = static_cast<uint8_t *>(mem);
    b.size_ = size_t(size);
    return b;
  }

  ByteBuffer(const ByteBuffer &) = delete;
  ByteBuffer &operator=(const ByteBuffer &) = delete;

  ByteBuffer(ByteBuffer &&b) noexcept
      : data_(std::exchange(b.data_, nullptr)), size_(std::exchange(b.size_, 0))
  {
  }
  ByteBuffer &operator=(ByteBuffer &&b) noexcept
  {
    if (this != &b) {
      release();
      data_ = std::exchange(b.data_, nullptr);
      size_ = std::exchange(b.size_, 0);
    }
    return *this;
  }

  ~ByteBuffer()
  {
    release();
  }

  uint8_t *data()
  {
    return data_;
  }
  const uint8_t *data() const
  {
    return data_;
  }
  size_t size() const
  {
    return size_;
  }
  std::span<const uint8_t> span() const
  {
    return {data_, size_};
  }
  std::span<uint8_t> span()
  {
    return {data_, size_};
  }

  /**
   * Shrinks the logical size without reallocating. Growing is not supported: callers
   * that grow (streaming decompression) allocate a new buffer and copy.
   */
  void truncate(size_t size)
  {
    if (size < size_) {
      size_ = size;
    }
  }

private:
  void release()
  {
    if (data_) {
      litestl::alloc::release(data_);
      data_ = nullptr;
    }
    size_ = 0;
  }

  uint8_t *data_ = nullptr;
  size_t size_ = 0;
};

} // namespace bx
