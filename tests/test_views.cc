/* Views, pointer resolution, ListBase iteration, CD layer typing and JSON
 * materialization, on synthetic files in every byte order, pointer size and header style.
 */

#include "blend/view.h"
#include "format/aliases.h"
#include "value/materialize.h"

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

ByteBuffer make_file(Endian endian, int ptr, HeaderStyle style)
{
  BlendBuilder b(endian, ptr, style);
  /* Struct 0 is Link, as in pre-5.0 files: blocks with SDNA index 0 are raw. */
  b.add_struct("Link", {{"void", "*next"}, {"void", "*prev"}});
  const int s_id = b.add_struct("ID",
                                {{"void", "*next"},
                                 {"void", "*prev"},
                                 {"char", "name[66]"},
                                 {"short", "flag"},
                                 {"int", "pad"}});
  b.add_struct("ListBase", {{"void", "*first"}, {"void", "*last"}});
  const int s_layer = b.add_struct(
      "CustomDataLayer", {{"int", "type"}, {"char", "name[8]"}, {"void", "*data"}});
  b.add_struct("CustomData", {{"CustomDataLayer", "*layers"}, {"int", "totlayer"}});
  const int s_prop = b.add_struct("MFloatProperty", {{"float", "f"}});
  const int s_item = b.add_struct(
      "Item",
      {{"void", "*next"}, {"void", "*prev"}, {"int", "value"}, {"char", "*label"}});
  const int s_mat = b.add_struct("Material", {{"ID", "id"}, {"float", "r"}});
  const int s_mesh = b.add_struct("Mesh",
                                  {{"ID", "id"},
                                   {"CustomData", "vdata"},
                                   {"ListBase", "items"},
                                   {"float", "(*co)[3]"},
                                   {"Material", "**mat"},
                                   {"Material", "*ma"},
                                   {"int", "totvert"}});
  const int s_glob = b.add_struct("FileGlobal",
                                  {{"char", "subvstr[4]"},
                                   {"short", "subversion"},
                                   {"short", "minversion"},
                                   {"short", "minsubversion"},
                                   {"char", "build_hash[16]"}});
  (void)s_id;

  auto P = [&](BytesOut &o, uint64_t v) -> BytesOut & {
    return ptr == 4 ? o.put<uint32_t>(uint32_t(v)) : o.put<uint64_t>(v);
  };
  auto id = [&](BytesOut &o, const char *name) {
    o.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
  };

  BytesOut glob = b.out();
  glob.fixed_str("   1", 4).put<int16_t>(1).put<int16_t>(280).put<int16_t>(0);
  glob.fixed_str("abc", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  BytesOut ma = b.out();
  id(ma, "MAred");
  ma.put<float>(0.5f);
  b.block("MA\0\0", s_mat, 1, 0x5000, ma);

  BytesOut me = b.out();
  id(me, "MECube");
  P(me, 0x2000).put<int32_t>(2); /* vdata */
  P(P(me, 0x2100), 0x2200);      /* items */
  P(me, 0x2300);                 /* co */
  P(me, 0x2400);                 /* mat */
  P(me, 0x5000);                 /* ma */
  me.put<int32_t>(3);            /* totvert */
  b.block("ME\0\0", s_mesh, 1, 0x1000, me);

  BytesOut layers = b.out();
  P(layers.put<int32_t>(14).fixed_str("orco", 8), 0x2500);   /* raw float[3] */
  P(layers.put<int32_t>(10).fixed_str("weight", 8), 0x2600); /* MFloatProperty */
  b.block("DATA", s_layer, 2, 0x2000, layers);

  BytesOut item1 = b.out();
  P(P(item1, 0x2200), 0).put<int32_t>(11);
  P(item1, 0x2700);
  b.block("DATA", s_item, 1, 0x2100, item1);
  BytesOut item2 = b.out();
  P(P(item2, 0x9999), 0x2100).put<int32_t>(22); /* next dangles */
  P(item2, 0);
  b.block("DATA", s_item, 1, 0x2200, item2);

  BytesOut co = b.out();
  for (int i = 0; i < 9; i++) {
    co.put<float>(1.0f + float(i));
  }
  b.block("DATA", 0, 1, 0x2300, co);
  BytesOut mat = b.out();
  P(mat, 0x5000);
  b.block("DATA", 0, 1, 0x2400, mat);
  BytesOut orco = b.out();
  for (int i = 0; i < 9; i++) {
    orco.put<float>(-float(i));
  }
  b.block("DATA", 0, 1, 0x2500, orco);
  BytesOut weights = b.out();
  weights.put<float>(0.25f).put<float>(0.5f).put<float>(0.75f);
  b.block("DATA", s_prop, 3, 0x2600, weights);
  BytesOut label = b.out();
  label.fixed_str("hello", 8);
  b.block("DATA", 0, 1, 0x2700, label);

  /* A second mesh reusing address 0x2300 for different data. */
  BytesOut me2 = b.out();
  id(me2, "MEOther");
  P(me2, 0).put<int32_t>(0);
  P(P(me2, 0), 0);
  P(me2, 0x2300);
  P(P(me2, 0), 0);
  me2.put<int32_t>(1);
  b.block("ME\0\0", s_mesh, 1, 0x1100, me2);
  BytesOut co2 = b.out();
  co2.put<float>(7.0f).put<float>(8.0f).put<float>(9.0f);
  b.block("DATA", 0, 1, 0x2300, co2);
  return b.build();
}

void check_contains(std::string_view text, const char *needle)
{
  if (text.find(needle) == std::string_view::npos) {
    fprintf(stderr, "missing: %s\n", needle);
    test_assert(false);
  }
}

void test_file(Endian endian, int ptr, HeaderStyle style)
{
  printf("views: %s-endian, %d-byte pointers, %s header\n",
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

  int32_t cube = -1, other = -1;
  for (int32_t b : f.id_blocks()) {
    if (f.id_name(f.blocks()[b]) == "MECube") {
      cube = b;
    }
    if (f.id_name(f.blocks()[b]) == "MEOther") {
      other = b;
    }
  }
  test_assert(cube != -1 && other != -1);
  const StructView mesh = id_view(f, cube);
  test_assert(mesh.type_name() == "Mesh");

  /* Fields by stored and by current name. */
  test_assert(mesh.field("totvert")->as_int() == 3);
  test_assert(mesh.field("verts_num") && mesh.field("verts_num")->as_int() == 3);
  test_assert(mesh.field("id")->as_struct().field("name")->as_string() == "MECube");
  test_assert(!mesh.field("nonexistent"));

  /* (*co)[3] into a raw block: three float[3]. Scoped: Other's 0x2300 is different. */
  const Target co = mesh.field("co")->deref();
  test_assert(co.shape == Target::Shape::Prims && co.prim == Prim::F32);
  test_assert(co.components == 3 && co.count == 3);
  test_assert(f.reader().f32(co.offset) == 1.0f);
  const Target co2 = id_view(f, other).field("co")->deref();
  test_assert(co2.found() && co2.block != co.block && f.reader().f32(co2.offset) == 7.0f);

  /* Material *ma resolves to the ID; Material **mat is an array of pointers. */
  const Target ma = mesh.field("ma")->deref();
  test_assert(ma.shape == Target::Shape::Structs && f.blocks()[ma.block].code.is_id());
  const Target mat = mesh.field("mat")->deref();
  test_assert(mat.shape == Target::Shape::Pointers && mat.count == 1);

  /* CustomData layers: a typed array of two. */
  const StructView vdata = mesh.field("vdata")->as_struct();
  const Target layers = vdata.field("layers")->deref();
  test_assert(layers.shape == Target::Shape::Structs && layers.count == 2);
  test_assert(target_struct(f, layers, 1).field("name")->as_string() == "weight");

  /* ListBase: two items, then a dangling next. */
  ListIter it(f, mesh.field("items")->as_struct());
  StructView i1 = it.next();
  StructView i2 = it.next();
  test_assert(i1.valid() && i1.field("value")->as_int() == 11);
  test_assert(i2.valid() && i2.field("value")->as_int() == 22);
  test_assert(!it.next().valid());
  test_assert(it.dangling() == 0x9999);

  /* JSON: depth 3 reaches CD layer data. */
  JsonWriter w(false);
  MaterializeOptions opts;
  opts.depth = 3;
  Materializer m(f, w, opts);
  m.write_struct(mesh, opts.depth);
  w.finish();
  const std::string_view text = w.text();
  check_contains(text, "\"$id\":\"ME:Cube\"");
  check_contains(text, "\"$cd_type\":\"ORCO\"");
  check_contains(text, "\"$cd_type\":\"PROP_FLOAT\"");
  check_contains(text, "\"$t\":\"float[3]\",\"n\":3");
  check_contains(text, "\"$t\":\"MFloatProperty\",\"n\":3");
  check_contains(text, "\"label\":\"hello\"");
  check_contains(text, "\"ma\":{\"$ref\":\"MA:red\"}");
  check_contains(text, "\"mat\":[{\"$ref\":\"MA:red\"}]");
  check_contains(text, "{\"$dangling\":\"0x9999\"}");

  /* Elision: two of three elements shown, the omitted range named, stats over all. */
  JsonWriter w2(false);
  opts.max_items = 2;
  Materializer m2(f, w2, opts);
  m2.write_pointer(co, 1);
  w2.finish();
  check_contains(w2.text(), "\"elided\":{\"start\":2,\"end\":3}");
  check_contains(w2.text(), "\"stats\":{\"min\":[1,2,3],\"max\":[7,8,9]}");

  /* At depth 0 a DATA pointer is a reference with the owner's name. */
  JsonWriter w3(false);
  Materializer m3(f, w3, opts);
  m3.write_pointer(co, 0);
  w3.finish();
  check_contains(w3.text(), "{\"$ref\":\"ME:Cube/0x2300\"}");
}

} // namespace

int main()
{
  test_file(Endian::Little, 8, HeaderStyle::Legacy);
  test_file(Endian::Little, 4, HeaderStyle::Legacy);
  test_file(Endian::Big, 8, HeaderStyle::Legacy);
  test_file(Endian::Big, 4, HeaderStyle::Legacy);
  test_file(Endian::Little, 8, HeaderStyle::New17);

  /* Aliases. */
  test_assert(current_struct_name("Lamp") == "Light");
  test_assert(current_member_name("Mesh", "totvert") == "verts_num");
  test_assert(current_member_name("Mesh", "nope") == "nope");
  return test_end();
}
