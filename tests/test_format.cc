/* Unit tests for the container layer: headers, member declarators, SDNA, the block scan
 * and BlendFile, on synthetic files in every byte order, pointer size and header style.
 */

#include "blend/blend_file.h"
#include "format/blocks.h"
#include "format/header.h"
#include "format/sdna.h"
#include "support/blend_builder.h"

#include "litestl/tests/test_util.h"

#include <cstdio>
#include <cstring>

using namespace bx;
using bx::test::BlendBuilder;
using bx::test::BytesOut;
using bx::test::HeaderStyle;

test_init;

static std::span<const uint8_t> str_bytes(const char *s)
{
  return {reinterpret_cast<const uint8_t *>(s), strlen(s)};
}

static void test_headers()
{
  Result<FileHeader> a = parse_header(str_bytes("BLENDER-v280RENDH"));
  test_assert(a.is_ok());
  if (a.is_ok()) {
    test_assert(a->pointer_size == 8 && a->endian == Endian::Little && a->version == 280);
    test_assert(a->bhead == BHeadKind::SmallBHead8 && a->size == 12);
  }

  Result<FileHeader> b = parse_header(str_bytes("BLENDER_V249xxxx"));
  test_assert(b.is_ok());
  if (b.is_ok()) {
    test_assert(b->pointer_size == 4 && b->endian == Endian::Big && b->version == 249);
    test_assert(b->bhead == BHeadKind::BHead4 && b->bhead_size() == 20);
  }

  Result<FileHeader> c = parse_header(str_bytes("BLENDER17-01v0503REND"));
  test_assert(c.is_ok());
  if (c.is_ok()) {
    test_assert(c->version == 503 && c->format_version == 1 && c->size == 17);
    test_assert(c->bhead == BHeadKind::LargeBHead8 && c->bhead_size() == 32);
  }

  test_assert(parse_header(str_bytes("BLENDER17-02v0600xxxx")).status().code() ==
              ErrorCode::Unsupported);
  test_assert(parse_header(str_bytes("BLENDER99-01v0600xxxx")).status().code() ==
              ErrorCode::Unsupported);
  test_assert(parse_header(str_bytes("NOTBLENDER-v280")).status().code() ==
              ErrorCode::Format);
  test_assert(parse_header(str_bytes("BLENDER-v2")).status().code() == ErrorCode::Format);
  test_assert(parse_header(str_bytes("BLENDER-x280xxxx")).status().code() ==
              ErrorCode::Format);
}

static void test_member_decls()
{
  struct Case {
    const char *name;
    const char *id;
    int depth;
    bool paren;
    int ndims;
    int64_t len;
  } cases[] = {
      {"x", "x", 0, false, 0, 1},
      {"x[3]", "x", 0, false, 1, 3},
      {"x[2][3]", "x", 0, false, 2, 6},
      {"x[2][3][4]", "x", 0, false, 3, 24},
      {"*x", "x", 1, false, 0, 1},
      {"**x", "x", 2, false, 0, 1},
      {"*x[18]", "x", 1, false, 1, 18},
      {"*x[3][2]", "x", 1, false, 2, 6},
      {"*gputexture[3][2][2]", "gputexture", 1, false, 3, 12},
      {"(*func)()", "func", 1, true, 0, 1},
      {"(*co)[3]", "co", 1, true, 1, 1},
      {"name_2[66]", "name_2", 0, false, 1, 66},
  };
  for (const Case &c : cases) {
    MemberDecl d;
    const bool ok = parse_member_decl(c.name, d);
    test_assert(ok);
    if (!ok) {
      fprintf(stderr, "  failed to parse '%s'\n", c.name);
      continue;
    }
    test_assert(d.id == c.id);
    test_assert(d.pointer_depth == c.depth);
    test_assert(d.paren_pointer == c.paren);
    test_assert(d.ndims == c.ndims);
    test_assert(d.array_len() == c.len);
    test_assert(d.is_pointer() == (c.depth > 0));
  }
  for (const char *bad :
       {"", "[3]", "x[", "x[a]", "x[3", "(*x", "*", "x y", "x[1][2][3][4][5]"})
  {
    MemberDecl d;
    test_assert(!parse_member_decl(bad, d));
  }
}

/* A small file with the same shapes as a real one: GLOB, two meshes with DATA, a
 * library with one placeholder. Returns the bytes; sets the expected struct sizes. */
static ByteBuffer make_file(Endian endian, int ptr, HeaderStyle style)
{
  BlendBuilder b(endian, ptr, style);
  const int s_id = b.add_struct("ID",
                                {{"void", "*next"},
                                 {"void", "*prev"},
                                 {"char", "name[66]"},
                                 {"short", "flag"},
                                 {"int", "pad"}});
  const int s_mesh = b.add_struct("Mesh",
                                  {{"ID", "id"},
                                   {"int", "totvert"},
                                   {"float", "(*co)[3]"},
                                   {"void", "*mat[2]"},
                                   {"float", "loc[3]"},
                                   {"int", "(*func)()"}});
  const int s_lib = b.add_struct("Library", {{"ID", "id"}, {"char", "name[1024]"}});
  const int s_glob = b.add_struct("FileGlobal",
                                  {{"char", "subvstr[4]"},
                                   {"short", "subversion"},
                                   {"short", "minversion"},
                                   {"short", "minsubversion"},
                                   {"char", "build_hash[16]"}});

  auto id = [&](BytesOut &o, const char *name) {
    o.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
  };
  auto mesh = [&](const char *name, int totvert) {
    BytesOut o = b.out();
    id(o, name);
    o.put<int32_t>(totvert).zeros(size_t(3 * ptr));
    o.put<float>(1.5f).put<float>(-2.0f).put<float>(3.25f).zeros(size_t(ptr));
    return o;
  };

  BytesOut glob = b.out();
  glob.fixed_str("   7", 4).put<int16_t>(7).put<int16_t>(280).put<int16_t>(3);
  glob.fixed_str("abc123", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  b.block("ME\0\0", s_mesh, 1, 0x1000, mesh("MECube", 8));
  BytesOut raw = b.out();
  raw.put<float>(0.0f).put<float>(1.0f).put<float>(2.0f);
  b.block("DATA", 0, 1, 0x2000, raw);
  b.block("DATA", 0, 1, 0x2010, raw);
  b.block("ME\0\0", s_mesh, 1, 0x1100, mesh("MEPlane", 4));
  b.block("DATA", 0, 1, 0x2000, raw); /* same old pointer as in Cube: scoped per ID */

  BytesOut lib = b.out();
  id(lib, "LIlib.blend");
  lib.fixed_str("//lib.blend", 1024);
  b.block("LI\0\0", s_lib, 1, 0x3000, lib);
  BytesOut ph = b.out();
  id(ph, "OBRig");
  b.block("ID\0\0", s_id, 1, 0x3100, ph);
  return b.build();
}

static void test_synthetic_file(Endian endian, int ptr, HeaderStyle style)
{
  printf("synthetic file: %s-endian, %d-byte pointers, %s header\n",
         endian == Endian::Little ? "little" : "big",
         ptr,
         style == HeaderStyle::Legacy ? "legacy" : "17-byte");
  BlendBytes bytes;
  bytes.bytes = make_file(endian, ptr, style);
  Result<BlendFile> opened = BlendFile::from_bytes(std::move(bytes));
  test_assert(opened.is_ok());
  if (!opened.is_ok()) {
    fprintf(stderr, "  %s\n", opened.status().message().c_str());
    return;
  }
  const BlendFile &f = opened.value();
  const Sdna &sdna = f.sdna();

  test_assert(f.header().pointer_size == ptr);
  test_assert(f.header().endian == endian);
  test_assert(sdna.size_mismatch_count() == 0);
  test_assert(f.bad_sdna_index_count() == 0);

  /* GLOB, ME, DATA, DATA, ME, DATA, LI, ID, DNA1 (ENDB is not indexed). */
  const BlockList &bl = f.blocks();
  test_assert(bl.size() == 9);
  if (bl.size() != 9) {
    return;
  }
  test_assert(bl[0].code == codes::GLOB && bl[0].owner == -1);
  test_assert(bl[1].code == BlockCode::id('M', 'E') && bl[1].old == 0x1000);
  test_assert(bl[2].owner == 1 && bl[3].owner == 1);
  test_assert(bl[5].owner == 4 && bl[5].old == 0x2000);
  test_assert(bl[6].code == codes::LI && bl[6].library == -1);
  test_assert(bl[7].code == codes::ID && bl[7].library == 6);
  test_assert(bl[1].library == -1 && bl[4].library == -1);
  test_assert(bl[8].code == codes::DNA1);
  test_assert(f.id_blocks().size() == 4);

  test_assert(f.id_name(bl[1]) == "MECube");
  test_assert(f.id_name(bl[4]) == "MEPlane");
  test_assert(f.id_name(bl[7]) == "OBRig");
  test_assert(f.id_name(bl[2]).empty());
  test_assert(f.library_path(bl[6]) == "//lib.blend");
  test_assert(f.block_struct_name(bl[1]) == "Mesh");

  test_assert(f.global().subversion == 7);
  test_assert(f.global().min_version == 280);
  test_assert(f.global().min_subversion == 3);
  test_assert(f.global().build_hash == "abc123");

  /* Layout: running sums, pointers sized by the header. */
  const int mesh = sdna.find_struct("Mesh");
  test_assert(mesh != -1);
  test_assert(sdna.find_struct("NoSuchStruct") == -1);
  if (mesh == -1) {
    return;
  }
  const int64_t id_size = 2 * ptr + 66 + 2 + 4;
  test_assert(sdna.struct_at(mesh).size == id_size + 4 + 4 * ptr + 12);
  const Member *totvert = sdna.find_member(mesh, "totvert");
  const Member *co = sdna.find_member(mesh, "co");
  const Member *mat = sdna.find_member(mesh, "mat");
  const Member *loc = sdna.find_member(mesh, "loc");
  const Member *func = sdna.find_member(mesh, "func");
  test_assert(totvert && co && mat && loc && func);
  if (!(totvert && co && mat && loc && func)) {
    return;
  }
  test_assert(sdna.find_member(mesh, "id")->kind == MemberKind::Struct);
  test_assert(totvert->offset == id_size && totvert->prim == Prim::I32);
  test_assert(co->kind == MemberKind::Pointer && co->size == ptr &&
              co->decl.paren_pointer);
  test_assert(mat->kind == MemberKind::Pointer && mat->size == 2 * ptr);
  test_assert(loc->prim == Prim::F32 && loc->size == 12 &&
              loc->offset == id_size + 4 + 3 * ptr);
  test_assert(func->size == ptr);

  /* Values come back in host order whatever the file's byte order. */
  const EndianReader &r = f.reader();
  test_assert(r.i32(size_t(bl[1].offset + totvert->offset)) == 8);
  test_assert(r.i32(size_t(bl[4].offset + totvert->offset)) == 4);
  test_assert(r.f32(size_t(bl[1].offset + loc->offset + 4)) == -2.0f);
  test_assert(!r.failed());
}

static void test_scan_errors()
{
  /* Cut a valid file inside its last block's payload. */
  ByteBuffer full = make_file(Endian::Little, 8, HeaderStyle::Legacy);
  const size_t cut = full.size() - 40;
  BlendBytes truncated;
  truncated.bytes = ByteBuffer(cut);
  memcpy(truncated.bytes.data(), full.data(), cut);
  Result<BlendFile> t = BlendFile::from_bytes(std::move(truncated));
  test_assert(!t.is_ok());
  test_assert(t.status().code() == ErrorCode::Format);

  /* A negative block length. */
  BlendBuilder b(Endian::Little, 8);
  ByteBuffer neg = b.build();
  const int32_t minus_one = -1;
  memcpy(neg.data() + 12 + 4, &minus_one, 4); /* the DNA1 header's length */
  BlendBytes nb;
  nb.bytes = std::move(neg);
  test_assert(BlendFile::from_bytes(std::move(nb)).status().code() == ErrorCode::Format);

  /* No DNA1 at all: just a header and ENDB. */
  BlendBytes empty;
  const char text[] = "BLENDER-v280ENDB";
  empty.bytes = ByteBuffer(sizeof(text) - 1);
  memcpy(empty.bytes.data(), text, sizeof(text) - 1);
  Result<BlendFile> e = BlendFile::from_bytes(std::move(empty));
  test_assert(!e.is_ok() && e.status().code() == ErrorCode::Format);
}

int main()
{
  test_headers();
  test_member_decls();
  test_synthetic_file(Endian::Little, 8, HeaderStyle::Legacy);
  test_synthetic_file(Endian::Little, 4, HeaderStyle::Legacy);
  test_synthetic_file(Endian::Big, 8, HeaderStyle::Legacy);
  test_synthetic_file(Endian::Big, 4, HeaderStyle::Legacy);
  test_synthetic_file(Endian::Little, 8, HeaderStyle::New17);
  test_scan_errors();
  return test_end();
}
