/* Following linked libraries (src/blend/lib_path, libraries, links): path rules, lookup,
 * the closure of linked IDs, and queries across files. Three synthetic files link each
 * other: scenes/main.blend links from lib/rig.blend, which links back to main and on to
 * lib/tex.blend, which links back to rig under another case. */

#include "blend/lib_path.h"
#include "blend/libraries.h"
#include "blend/links.h"
#include "query/eval.h"

#include "support/blend_builder.h"

#include "litestl/tests/test_util.h"

#include <cstdio>
#include <cstring>

using namespace bx;
using bx::test::BlendBuilder;
using bx::test::BytesOut;
using bx::test::HeaderStyle;

test_init;

namespace {

constexpr int WEAK = 1 << 11;

std::string_view sv(const util::string &s)
{
  return std::string_view(s.c_str(), s.size());
}

void check_paths()
{
  util::string out;
  test_assert(libpath::normalize("C:\\a\\.\\b\\..\\c.blend", out) &&
              sv(out) == "C:/a/c.blend");
  test_assert(libpath::normalize("/a//b/../../c", out) && sv(out) == "/c");
  test_assert(!libpath::normalize("scenes/../../x.blend", out));
  test_assert(!libpath::normalize("C:/..", out));
  test_assert(libpath::resolve("//..\\Female1.blend", "C:/b/c/Scenes/S1.blend", out) &&
              sv(out) == "C:/b/c/Female1.blend");
  test_assert(libpath::resolve("//x.blend", "S1.blend", out) && sv(out) == "x.blend");
  test_assert(!libpath::resolve("//../x.blend", "S1.blend", out));
  test_assert(libpath::resolve("D:\\lib\\x.blend", "C:/a/S1.blend", out) &&
              sv(out) == "D:/lib/x.blend");
  test_assert(
      libpath::same("C:/Blender/Characters/x.blend", "c:/blender/characters/X.blend"));
  test_assert(!libpath::same("/home/a/x.blend", "/home/a/X.blend"));
  test_assert(sv(libpath::relative_to("C:/p/lib/tex.blend", "C:/p/scenes/main.blend")) ==
              "//../lib/tex.blend");
  test_assert(sv(libpath::relative_to("C:/p/x.blend", "C:/p/main.blend")) == "//x.blend");
  test_assert(sv(libpath::relative_to("D:/x.blend", "C:/p/main.blend")) == "D:/x.blend");
}

/* The DNA shared by the three files. ID pointers are `void *`, as `next` and `prev` are
 * in Blender, so only the skip rules keep them from being followed. */
struct Dna {
  int id, lib, ma, key, me, ob;
};

Dna add_dna(BlendBuilder &b)
{
  Dna d;
  b.add_struct("Link", {{"void", "*next"}, {"void", "*prev"}});
  d.id = b.add_struct("ID",
                      {{"void", "*next"},
                       {"void", "*prev"},
                       {"void", "*newid"},
                       {"void", "*lib"},
                       {"char", "name[66]"},
                       {"short", "flag"},
                       {"int", "pad"}});
  d.lib = b.add_struct("Library", {{"ID", "id"}, {"char", "name[64]"}});
  d.ma = b.add_struct("Material", {{"ID", "id"}, {"void", "*nodetree"}});
  d.key = b.add_struct("Key", {{"ID", "id"}, {"void", "*from"}});
  d.me = b.add_struct("Mesh",
                      {{"ID", "id"},
                       {"Key", "*key"},
                       {"Material", "**mat"},
                       {"short", "totcol"},
                       {"short", "pad"},
                       {"int", "pad2"}});
  d.ob =
      b.add_struct("Object", {{"ID", "id"}, {"void", "*data"}, {"void", "*proxy_from"}});
  return d;
}

void ptr(BlendBuilder &b, BytesOut &o, uint64_t v)
{
  if (b.pointer_size() == 8) {
    o.put<uint64_t>(v);
  } else {
    o.put<uint32_t>(uint32_t(v));
  }
}

BytesOut id_bytes(BlendBuilder &b, const char *name, uint64_t next = 0, int flag = 0)
{
  BytesOut o = b.out();
  ptr(b, o, next);
  ptr(b, o, 0);
  ptr(b, o, 0);
  ptr(b, o, 0);
  o.fixed_str(name, 66);
  o.put<int16_t>(int16_t(flag)).put<int32_t>(0);
  return o;
}

void library(BlendBuilder &b, const Dna &d, uint64_t old, const char *path)
{
  BytesOut o = id_bytes(b, "LIlib");
  o.fixed_str(path, 64);
  b.block("LI\0\0", d.lib, 1, old, o);
}

void placeholder(
    BlendBuilder &b, const Dna &d, uint64_t old, const char *name, int flag = 0)
{
  b.block("ID\0\0", d.id, 1, old, id_bytes(b, name, 0, flag));
}

void material(BlendBuilder &b,
              const Dna &d,
              uint64_t old,
              const char *name,
              uint64_t tree,
              const char *code = "MA\0\0")
{
  BytesOut o = id_bytes(b, name);
  ptr(b, o, tree);
  b.block(code, d.ma, 1, old, o);
}

void mesh(BlendBuilder &b,
          const Dna &d,
          uint64_t old,
          const char *name,
          uint64_t next,
          uint64_t key,
          std::initializer_list<uint64_t> mats)
{
  BytesOut o = id_bytes(b, name, next);
  ptr(b, o, key);
  ptr(b, o, mats.size() ? old + 0x10 : 0);
  o.put<int16_t>(int16_t(mats.size())).put<int16_t>(0).put<int32_t>(0);
  b.block("ME\0\0", d.me, 1, old, o);
  if (mats.size()) {
    BytesOut arr = b.out();
    for (uint64_t m : mats) {
      ptr(b, arr, m);
    }
    b.block("DATA", 0, int64_t(mats.size()), old + 0x10, arr);
  }
}

void object(BlendBuilder &b, const Dna &d, uint64_t old, const char *name, uint64_t data)
{
  BytesOut o = id_bytes(b, name);
  ptr(b, o, data);
  ptr(b, o, 0);
  b.block("OB\0\0", d.ob, 1, old, o);
}

ByteBuffer make_main(Endian e, int p)
{
  BlendBuilder b(e, p, HeaderStyle::Legacy);
  const Dna d = add_dna(b);
  object(b, d, 0x1000, "OBHero", 0x2000);
  library(b, d, 0x3000, "//..\\lib\\rig.blend");
  placeholder(b, d, 0x2000, "MEBody");
  placeholder(b, d, 0x2100, "OBWeak", WEAK);
  placeholder(b, d, 0x2200, "MEGone");
  placeholder(b, d, 0x2300, "GPPencil");
  library(b, d, 0x3100, "//missing.blend");
  placeholder(b, d, 0x2400, "MAAbsent");
  return b.build();
}

ByteBuffer make_rig(Endian e, int p)
{
  BlendBuilder b(e, p, HeaderStyle::Legacy);
  const Dna d = add_dna(b);
  /* Body's `id.next` leads to Other, and Key.from too: neither is followed. */
  mesh(b, d, 0x100, "MEBody", 0x300, 0x500, {0x400, 0x900, 0x910});
  mesh(b, d, 0x200, "MEBody", 0, 0, {}); /* a second Body: the first one wins */
  mesh(b, d, 0x300, "MEOther", 0, 0, {});
  material(b, d, 0x400, "MASkin", 0);
  object(b, d, 0x600, "OBWeak", 0);
  {
    BytesOut o = id_bytes(b, "KEKey");
    ptr(b, o, 0x300);
    b.block("KE\0\0", d.key, 1, 0x500, o);
  }
  material(b, d, 0x700, "GDPencil", 0, "GD\0\0"); /* legacy Grease Pencil */
  library(b, d, 0x800, "//../scenes/main.blend");
  placeholder(b, d, 0x900, "MAHome");
  library(b, d, 0x810, "//tex.blend");
  placeholder(b, d, 0x910, "MAShared");
  return b.build();
}

ByteBuffer make_tex(Endian e, int p)
{
  BlendBuilder b(e, p, HeaderStyle::Legacy);
  const Dna d = add_dna(b);
  material(b, d, 0x100, "MAShared", 0x200);
  library(b, d, 0x300, "//RIG.blend");
  placeholder(b, d, 0x200, "MASkin");
  return b.build();
}

int32_t find_id(const BlendFile &f, std::string_view name)
{
  for (int32_t b : f.id_blocks()) {
    if (f.id_name(f.blocks()[b]) == name && f.blocks()[b].code != codes::ID) {
      return b;
    }
  }
  return -1;
}

int32_t find_placeholder(const BlendFile &f, std::string_view name)
{
  for (int32_t b : f.id_blocks()) {
    if (f.id_name(f.blocks()[b]) == name && f.blocks()[b].code == codes::ID) {
      return b;
    }
  }
  return -1;
}

int entry_named(const Libraries &libs, std::string_view key)
{
  for (int i = 0; i < libs.size(); i++) {
    if (sv(libs.entry(i).key) == key) {
      return i;
    }
  }
  return -1;
}

bool query(const BlendFile &f, const char *q, const char *want)
{
  JsonWriter w(false);
  MaterializeOptions opts;
  opts.depth = 1;
  const Status st = query::run_query(f, q, opts, w);
  std::string_view text = st.is_ok() ? w.text() : std::string_view(st.message().c_str());
  while (!text.empty() && text.back() == '\n') {
    text.remove_suffix(1);
  }
  if (text.find(want) == std::string_view::npos) {
    fprintf(stderr,
            "query %s\n  got:  %.*s\n  want: %s\n",
            q,
            int(text.size()),
            text.data(),
            want);
    return false;
  }
  return true;
}

void check_files(Endian e, int p)
{
  printf("libraries: %s-endian, %d-byte pointers\n",
         e == Endian::Little ? "little" : "big",
         p);
  Result<BlendFile> opened =
      BlendFile::from_bytes(BlendBytes{make_main(e, p), Compression::None});
  test_assert(opened.is_ok());
  if (!opened.is_ok()) {
    return;
  }
  BlendFile &main = *opened;
  ProvidedLoader loader;
  loader.provide("C:/proj/lib/rig.blend", make_rig(e, p));
  loader.provide("c:/PROJ/lib/tex.blend", make_tex(e, p));
  Libraries libs(main, "C:\\proj\\scenes\\main.blend", &loader);

  /* Lookup. */
  const Followed body = libs.follow(main, find_placeholder(main, "MEBody"));
  test_assert(body.result == Followed::Result::Found);
  test_assert(body.file && body.file->blocks()[body.block].old == 0x100);
  test_assert(libs.follow(main, find_placeholder(main, "MEGone")).result ==
              Followed::Result::MissingId);
  test_assert(libs.follow(main, find_placeholder(main, "MAAbsent")).result ==
              Followed::Result::MissingLibrary);
  const Followed pencil = libs.follow(main, find_placeholder(main, "GPPencil"));
  test_assert(pencil.result == Followed::Result::Found);
  const BlendFile &rig = *body.file;
  test_assert(libs.follow(rig, find_placeholder(rig, "MAHome")).result ==
              Followed::Result::MainFile);

  /* The closure. */
  LinkClosure c;
  collect_linked(libs, c);
  util::Vector<std::string_view, 8> names;
  for (const LinkedId &id : c.ids) {
    const BlendFile &lf = *libs.entry(id.entry).file;
    names.append(lf.id_name(lf.blocks()[id.block]));
  }
  const char *want[] = {"MEBody", "GDPencil", "KEKey", "MASkin", "MAShared"};
  test_assert(names.size() == 5);
  for (const char *w : want) {
    bool seen = false;
    for (std::string_view n : names) {
      seen = seen || n == w;
    }
    if (!seen) {
      fprintf(stderr, "closure lacks %s\n", w);
      test_assert(false);
    }
  }

  /* Entries, states and labels. */
  const int rig_e = entry_named(libs, "C:/proj/lib/rig.blend");
  const int tex_e = entry_named(libs, "C:/proj/lib/tex.blend");
  const int miss_e = entry_named(libs, "C:/proj/scenes/missing.blend");
  test_assert(rig_e > 0 && tex_e > 0 && miss_e > 0);
  test_assert(libs.size() == 4); /* main, rig, missing, tex: RIG.blend is rig */
  test_assert(libs.label(rig_e) == "//..\\lib\\rig.blend");
  test_assert(libs.label(tex_e) == "//../lib/tex.blend");
  test_assert(libs.entry(rig_e).state == LibraryState::Open);
  test_assert(libs.entry(miss_e).state == LibraryState::Missing);
  test_assert(c.libraries.size() == 3);

  /* Queries follow links, and label what they reach. */
  test_assert(query(main, "object[\"Hero\"].data.name", "\"Body\""));
  test_assert(
      query(main, "object[\"Hero\"].data", "\"$library\":\"//..\\\\lib\\\\rig.blend\""));
  test_assert(
      query(main,
            "object[\"Hero\"].data.key",
            "\"from\":{\"$ref\":\"ME:Other\",\"library\":\"//..\\\\lib\\\\rig.blend\"}"));
  test_assert(query(main, "$linked | count", "5"));
  test_assert(query(main, "$libraries[*].status", "[\"open\",\"missing\",\"open\"]"));
  test_assert(query(main, "$libraries[-1].path", "\"//../lib/tex.blend\""));
  test_assert(
      query(main, "mesh[lib:'rig.blend':'Gone']", "\"$unresolved\":\"missing_id\""));
  test_assert(
      query(main, "mesh[\"Body\"]", "no local mesh named 'Body', but a linked one"));
}

void check_not_following()
{
  printf("libraries: following off\n");
  Result<BlendFile> opened =
      BlendFile::from_bytes(BlendBytes{make_main(Endian::Little, 8), Compression::None});
  test_assert(opened.is_ok());
  BlendFile &main = *opened;
  Libraries libs(main, "C:/proj/scenes/main.blend", nullptr);
  LinkClosure c;
  collect_linked(libs, c);
  test_assert(c.ids.size() == 0);
  test_assert(query(main, "object[\"Hero\"].data.name", "\"Body\""));
  test_assert(query(main, "object[\"Hero\"].data", "\"$type\":\"ID\""));
  test_assert(query(main, "$libraries[*].status", "[\"not_opened\",\"not_opened\"]"));
}

} // namespace

int main()
{
  check_paths();
  check_files(Endian::Little, 8);
  check_files(Endian::Big, 4);
  check_not_following();
  return test_end();
}
