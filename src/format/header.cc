#include "format/header.h"

#include <cstring>

namespace bx {

const char *bhead_kind_name(BHeadKind kind)
{
  switch (kind) {
  case BHeadKind::BHead4:
    return "BHead4";
  case BHeadKind::SmallBHead8:
    return "SmallBHead8";
  case BHeadKind::LargeBHead8:
    return "LargeBHead8";
  }
  return "unknown";
}

int FileHeader::bhead_size() const
{
  switch (bhead) {
  case BHeadKind::BHead4:
    return 20;
  case BHeadKind::SmallBHead8:
    return 24;
  case BHeadKind::LargeBHead8:
    return 32;
  }
  return 0;
}

static bool is_digit(uint8_t c)
{
  return c >= '0' && c <= '9';
}

/* Parses `count` ASCII digits; returns -1 if any is not a digit. */
static int parse_digits(const uint8_t *p, int count)
{
  int v = 0;
  for (int i = 0; i < count; i++) {
    if (!is_digit(p[i])) {
      return -1;
    }
    v = v * 10 + (p[i] - '0');
  }
  return v;
}

Result<FileHeader> parse_header(std::span<const uint8_t> bytes)
{
  if (bytes.size() < 12 || memcmp(bytes.data(), "BLENDER", 7) != 0) {
    return Status::error(ErrorCode::Format, "not a .blend file (no BLENDER magic)");
  }
  const uint8_t *b = bytes.data();
  FileHeader h;

  if (b[7] == '_' || b[7] == '-') {
    h.pointer_size = b[7] == '_' ? 4 : 8;
    if (b[8] != 'v' && b[8] != 'V') {
      return Status::error_at(ErrorCode::Format, 8, "bad endianness character in header");
    }
    h.endian = b[8] == 'v' ? Endian::Little : Endian::Big;
    h.version = parse_digits(b + 9, 3);
    if (h.version < 0) {
      return Status::error_at(ErrorCode::Format, 9, "bad version digits in header");
    }
    h.format_version = 0;
    h.size = 12;
    h.bhead = h.pointer_size == 4 ? BHeadKind::BHead4 : BHeadKind::SmallBHead8;
    return h;
  }

  const int header_size = parse_digits(b + 7, 2);
  if (header_size != 17) {
    return Status::error_at(ErrorCode::Unsupported,
                            7,
                            "unknown .blend header variant (header size field '%c%c')",
                            b[7],
                            b[8]);
  }
  if (bytes.size() < 17 || b[9] != '-' || b[12] != 'v') {
    return Status::error_at(ErrorCode::Format, 9, "malformed 17-byte .blend header");
  }
  h.format_version = parse_digits(b + 10, 2);
  if (h.format_version != 1) {
    return Status::error_at(ErrorCode::Unsupported,
                            10,
                            "unsupported .blend format version %d",
                            h.format_version);
  }
  h.version = parse_digits(b + 13, 4);
  if (h.version < 0) {
    return Status::error_at(ErrorCode::Format, 13, "bad version digits in header");
  }
  h.pointer_size = 8;
  h.endian = Endian::Little;
  h.size = 17;
  h.bhead = BHeadKind::LargeBHead8;
  return h;
}

} // namespace bx
