#include "format/blocks.h"

#include <climits>

namespace bx {

void BlockCode::to_string(char out[5]) const
{
  int n = 0;
  for (int i = 0; i < 4 && c[i]; i++) {
    out[n++] = c[i];
  }
  out[n] = 0;
}

const char *id_code_struct_name(BlockCode code)
{
  static const struct {
    char a, b;
    const char *name;
  } table[] = {
      {'S', 'C', "Scene"},
      {'L', 'I', "Library"},
      {'O', 'B', "Object"},
      {'M', 'E', "Mesh"},
      {'C', 'U', "Curve"},
      {'M', 'B', "MetaBall"},
      {'M', 'A', "Material"},
      {'T', 'E', "Tex"},
      {'I', 'M', "Image"},
      {'L', 'T', "Lattice"},
      {'L', 'A', "Light"},
      {'C', 'A', "Camera"},
      {'K', 'E', "Key"},
      {'W', 'O', "World"},
      {'S', 'R', "bScreen"},
      {'V', 'F', "VFont"},
      {'T', 'X', "Text"},
      {'S', 'K', "Speaker"},
      {'S', 'O', "bSound"},
      {'G', 'R', "Collection"},
      {'A', 'R', "bArmature"},
      {'A', 'C', "bAction"},
      {'N', 'T', "bNodeTree"},
      {'B', 'R', "Brush"},
      {'P', 'A', "ParticleSettings"},
      {'G', 'D', "bGPdata"},
      {'W', 'M', "wmWindowManager"},
      {'M', 'C', "MovieClip"},
      {'M', 'S', "Mask"},
      {'L', 'S', "FreestyleLineStyle"},
      {'P', 'L', "Palette"},
      {'P', 'C', "PaintCurve"},
      {'C', 'F', "CacheFile"},
      {'W', 'S', "WorkSpace"},
      {'L', 'P', "LightProbe"},
      {'C', 'V', "Curves"},
      {'P', 'T', "PointCloud"},
      {'V', 'O', "Volume"},
      {'G', 'P', "GreasePencil"},
  };
  for (const auto &e : table) {
    if (code.c[0] == e.a && code.c[1] == e.b && code.c[2] == 0) {
      return e.name;
    }
  }
  return "";
}

struct RawBHead {
  BlockCode code;
  int32_t sdna_index;
  int64_t count;
  int64_t length;
  uint64_t old;
};

static RawBHead read_bhead(const EndianReader &r, size_t off, BHeadKind kind)
{
  RawBHead h;
  /* The code is four characters, so it is copied, never byte-swapped. */
  std::span<const uint8_t> code = r.slice(off, 4);
  for (size_t i = 0; i < code.size(); i++) {
    h.code.c[i] = char(code[i]);
  }
  /* Big-endian Blender stored two-character ID codes as an int, so they read `\0\0OB`. */
  if (h.code.c[0] == 0 && h.code.c[1] == 0 && h.code.c[2] != 0 && h.code.c[3] != 0) {
    h.code = BlockCode::id(h.code.c[2], h.code.c[3]);
  }
  switch (kind) {
  case BHeadKind::BHead4:
    h.length = r.i32(off + 4);
    h.old = r.u32(off + 8);
    h.sdna_index = r.i32(off + 12);
    h.count = r.i32(off + 16);
    break;
  case BHeadKind::SmallBHead8:
    h.length = r.i32(off + 4);
    h.old = r.u64(off + 8);
    h.sdna_index = r.i32(off + 16);
    h.count = r.i32(off + 20);
    break;
  case BHeadKind::LargeBHead8:
    h.sdna_index = r.i32(off + 4);
    h.old = r.u64(off + 8);
    h.length = r.i64(off + 16);
    h.count = r.i64(off + 24);
    break;
  }
  return h;
}

Result<BlockList> scan_blocks(const FileHeader &header, const EndianReader &reader)
{
  BlockList blocks;
  const size_t bhead_size = size_t(header.bhead_size());
  size_t off = size_t(header.size);
  int32_t current_id = -1;
  int32_t current_library = -1;

  while (true) {
    if (off == reader.size()) {
      /* Blender tolerates a missing ENDB; so do we. */
      break;
    }
    /* Blender also accepts an ENDB whose header is cut short after the code. */
    if (reader.in_bounds(off, 4) && !reader.in_bounds(off, bhead_size)) {
      std::span<const uint8_t> code = reader.slice(off, 4);
      if (code[0] == 'E' && code[1] == 'N' && code[2] == 'D' && code[3] == 'B') {
        break;
      }
    }
    if (!reader.in_bounds(off, bhead_size)) {
      return Status::error_at(ErrorCode::Format, int64_t(off), "truncated block header");
    }

    const RawBHead h = read_bhead(reader, off, header.bhead);
    if (h.code == codes::ENDB) {
      break;
    }
    if (h.length < 0 || h.count < 0) {
      return Status::error_at(
          ErrorCode::Format, int64_t(off), "negative length or count in block header");
    }
    const size_t payload = off + bhead_size;
    if (!reader.in_bounds(payload, size_t(h.length))) {
      return Status::error_at(
          ErrorCode::Format, int64_t(off), "block payload runs past the end of the file");
    }
    if (blocks.size() == INT_MAX) {
      return Status::error(ErrorCode::Unsupported, "too many blocks");
    }

    BlockInfo info;
    info.code = h.code;
    info.sdna_index = h.sdna_index;
    info.count = h.count;
    info.length = h.length;
    info.old = h.old;
    info.offset = int64_t(payload);

    const int32_t index = int32_t(blocks.size());
    if (h.code == codes::DATA) {
      info.owner = current_id;
    } else if (h.code == codes::LI) {
      current_library = index;
      current_id = index;
    } else if (h.code.is_id()) {
      info.library = current_library;
      current_id = index;
    } else {
      /* GLOB, DNA1, REND, TEST, USER: they end any run of DATA blocks. */
      current_id = -1;
    }
    blocks.append(info);
    off = payload + size_t(h.length);
  }
  return blocks;
}

} // namespace bx
