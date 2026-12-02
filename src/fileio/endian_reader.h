#pragma once

/** \file
 * Random-access, bounds-checked reads of primitive values in a given byte order.
 *
 * Every primitive read from a .blend file goes through this, so big-endian files
 * (written by pre-5.0 Blender on PowerPC/SPARC) cost one byte swap per read and nothing
 * else. litestl's io::ByteReader is a forward-only little-endian cursor, hence this type.
 */

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>

namespace bx {

enum class Endian : uint8_t { Little, Big };

constexpr Endian host_endian()
{
  return std::endian::native == std::endian::little ? Endian::Little : Endian::Big;
}

template <typename T> T byteswap_value(T v)
{
  static_assert(std::is_trivially_copyable_v<T>);
  uint8_t b[sizeof(T)];
  memcpy(b, &v, sizeof(T));
  for (size_t i = 0; i < sizeof(T) / 2; i++) {
    const uint8_t t = b[i];
    b[i] = b[sizeof(T) - 1 - i];
    b[sizeof(T) - 1 - i] = t;
  }
  memcpy(&v, b, sizeof(T));
  return v;
}

class EndianReader {
public:
  EndianReader() = default;
  EndianReader(std::span<const uint8_t> bytes, Endian endian)
      : bytes_(bytes), swap_(endian != host_endian())
  {
  }

  size_t size() const
  {
    return bytes_.size();
  }
  std::span<const uint8_t> bytes() const
  {
    return bytes_;
  }
  bool swaps() const
  {
    return swap_;
  }

  bool in_bounds(size_t offset, size_t count) const
  {
    return offset <= bytes_.size() && count <= bytes_.size() - offset;
  }

  /**
   * Reads a T (integer or floating point) at `offset`. Out of range reads return 0 and
   * set the sticky failed() flag, so a decoder can check once at the end.
   */
  template <typename T> T get(size_t offset) const
  {
    static_assert(std::is_arithmetic_v<T>);
    if (!in_bounds(offset, sizeof(T))) {
      failed_ = true;
      return T(0);
    }
    T v;
    memcpy(&v, bytes_.data() + offset, sizeof(T));
    return swap_ ? byteswap_value(v) : v;
  }

  uint8_t u8(size_t off) const
  {
    return get<uint8_t>(off);
  }
  int16_t i16(size_t off) const
  {
    return get<int16_t>(off);
  }
  uint16_t u16(size_t off) const
  {
    return get<uint16_t>(off);
  }
  int32_t i32(size_t off) const
  {
    return get<int32_t>(off);
  }
  uint32_t u32(size_t off) const
  {
    return get<uint32_t>(off);
  }
  int64_t i64(size_t off) const
  {
    return get<int64_t>(off);
  }
  uint64_t u64(size_t off) const
  {
    return get<uint64_t>(off);
  }
  float f32(size_t off) const
  {
    return get<float>(off);
  }
  double f64(size_t off) const
  {
    return get<double>(off);
  }

  /** A pointer-sized unsigned value (4 or 8 bytes), widened to 64 bits. */
  uint64_t pointer(size_t off, int pointer_size) const
  {
    return pointer_size == 4 ? uint64_t(u32(off)) : u64(off);
  }

  /** Bytes at [offset, offset + count); empty (and failed()) if out of range. */
  std::span<const uint8_t> slice(size_t offset, size_t count) const
  {
    if (!in_bounds(offset, count)) {
      failed_ = true;
      return {};
    }
    return bytes_.subspan(offset, count);
  }

  bool failed() const
  {
    return failed_;
  }
  void clear_failed() const
  {
    failed_ = false;
  }

private:
  std::span<const uint8_t> bytes_;
  bool swap_ = false;
  mutable bool failed_ = false;
};

} // namespace bx
