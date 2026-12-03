#pragma once

/** \file
 * Where a command's output goes, a chunk at a time, so no document is ever held whole
 * in memory. Text is JSON; binary is the buffer-mode stream of bulk arrays
 * (docs/output-format.md, "Buffer mode").
 *
 * The CLI writes text to stdout and binary to the `--buffer` file. The wasm build
 * forwards both to a JavaScript object (src/bind/).
 */

#include <cstdint>
#include <span>

namespace bx {

class ByteSink {
public:
  virtual ~ByteSink() = default;

  virtual void text(std::span<const uint8_t> bytes) = 0;
  virtual void binary(std::span<const uint8_t> bytes) = 0;

  /** True once the receiver has refused data. Writers may stop early; the caller turns
   * it into an error. */
  virtual bool failed() const
  {
    return false;
  }
};

/** The binary stream of one document: arrays are appended at 16-byte boundaries, and
 * offsets count from the start of the stream. */
class BinaryOut {
public:
  explicit BinaryOut(ByteSink &sink) : sink_(sink)
  {
  }

  /** Writes `bytes` at the next 16-byte boundary and returns its offset. */
  uint64_t append(std::span<const uint8_t> bytes)
  {
    static constexpr uint8_t zeros[16] = {};
    const uint64_t pad = (16 - offset_ % 16) % 16;
    if (pad) {
      sink_.binary({zeros, size_t(pad)});
      offset_ += pad;
    }
    const uint64_t at = offset_;
    if (!bytes.empty()) {
      sink_.binary(bytes);
    }
    offset_ += bytes.size();
    return at;
  }

  uint64_t size() const
  {
    return offset_;
  }

private:
  ByteSink &sink_;
  uint64_t offset_ = 0;
};

} // namespace bx
