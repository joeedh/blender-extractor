#pragma once

/* A small synthetic file shaped like a real mesh, for view and query tests:
 * - MA "red" (r = 0.5) at 0x5000.
 * - ME "Cube" at 0x1000: two CustomData layers (raw ORCO float[3] x3 named "orco", and
 *   MFloatProperty x3 named "weight"); a ListBase of two Items (values 11 and 22, labels
 *   "hello" and null, the second's next dangling at 0x9999); co = (*co)[3] with
 *   1..9; mat = Material ** to "red"; ma = Material * to "red"; totvert = 3.
 * - ME "Other" at 0x1100, reusing address 0x2300 for co = (7, 8, 9); totvert = 1.
 * Struct 0 is Link, so blocks with SDNA index 0 are raw, as in pre-5.0 files. */

#include "support/blend_builder.h"

namespace bx::test {

inline ByteBuffer make_view_fixture(Endian endian, int ptr, HeaderStyle style)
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

} // namespace bx::test
