/* Mesh export on a synthetic 2.80-style mesh (legacy structs), in two byte orders and
 * pointer sizes, plus the rules on hand-built models. Expected values follow Blender 5.3,
 * as checked by tests/oracle on the corpus. */

#include "blend/blend_file.h"
#include "export/mesh/build.h"
#include "export/mesh/model_json.h"
#include "export/mesh/rules/rules.h"

#include "support/blend_builder.h"

#include "litestl/tests/test_util.h"

#include <cstring>

using namespace bx;
using bx::test::BlendBuilder;
using bx::test::BytesOut;
using bx::test::HeaderStyle;

test_init;

namespace {

/**
 * A quad and a triangle, with the triangle's MPoly stored first so the face-order rule
 * must sort them.
 * - Verts 0..4. Edges (0,1) (1,2) (2,3) (3,0) (1,4) (4,2).
 * - Vert 1 is selected and vert 2 hidden.
 * - Edge 0 is a seam, edge 1 is sharp, and edge 2 has crease 255.
 * - The triangle is flat with material 1; the quad is smooth with material 0.
 * - UV map "UVMap" is (i / 10, -i) at corner i, and corner 2 is pinned.
 * - Weights: vert 0 has (group 0, 0.5); vert 3 has (0, 0.25) and (1, 0.75).
 * - Float layers named "dup" on points (i) and on corners (100 + i).
 * - Skin radius (i, 10 + i, 99), with vert 0 a root and vert 4 loose.
 * - A paint mask layer with null data, which Blender drops.
 * - Face map values 7 (triangle) and 0 (quad). Three objects follow, in file order: a
 *   curve using the mesh with face map "NotMesh", a mesh object with "dup" (taken by the
 *   "dup" attribute), and a mesh object with "Fm0".
 * - An absolute Key (eval time 12.5) with "Basis" and "Smile". Smile is muted, has value
 *   0.5, pos 0.25, catmull-rom interpolation, and positions (i, 0, 0).
 */
ByteBuffer make_legacy_mesh(Endian endian, int ptr, int32_t totvert = 5)
{
  BlendBuilder b(endian, ptr, HeaderStyle::Legacy);
  b.set_version("280");
  b.add_struct("Link", {{"void", "*next"}, {"void", "*prev"}});
  b.add_struct("ID",
               {{"void", "*next"},
                {"void", "*prev"},
                {"char", "name[66]"},
                {"short", "flag"},
                {"int", "pad"}});
  const int s_layer = b.add_struct("CustomDataLayer",
                                   {{"int", "type"},
                                    {"int", "flag"},
                                    {"int", "active"},
                                    {"int", "active_rnd"},
                                    {"char", "name[64]"},
                                    {"void", "*data"}});
  b.add_struct("CustomData",
               {{"CustomDataLayer", "*layers"}, {"int", "totlayer"}, {"int", "pad"}});
  const int s_mvert = b.add_struct(
      "MVert",
      {{"float", "co[3]"}, {"short", "no[3]"}, {"char", "flag"}, {"char", "bweight"}});
  const int s_medge = b.add_struct("MEdge",
                                   {{"int", "v1"},
                                    {"int", "v2"},
                                    {"char", "crease"},
                                    {"char", "bweight"},
                                    {"short", "flag"}});
  const int s_mpoly = b.add_struct("MPoly",
                                   {{"int", "loopstart"},
                                    {"int", "totloop"},
                                    {"short", "mat_nr"},
                                    {"char", "flag"},
                                    {"char", "_pad"}});
  const int s_mloop = b.add_struct("MLoop", {{"int", "v"}, {"int", "e"}});
  const int s_uv = b.add_struct("MLoopUV", {{"float", "uv[2]"}, {"int", "flag"}});
  const int s_dw =
      b.add_struct("MDeformWeight", {{"int", "def_nr"}, {"float", "weight"}});
  const int s_dv = b.add_struct(
      "MDeformVert", {{"MDeformWeight", "*dw"}, {"int", "totweight"}, {"int", "flag"}});
  const int s_prop = b.add_struct("MFloatProperty", {{"float", "f"}});
  const int s_skin = b.add_struct("MVertSkin", {{"float", "radius[3]"}, {"int", "flag"}});
  const int s_mesh = b.add_struct("Mesh",
                                  {{"ID", "id"},
                                   {"CustomData", "vdata"},
                                   {"CustomData", "edata"},
                                   {"CustomData", "pdata"},
                                   {"CustomData", "ldata"},
                                   {"int", "totvert"},
                                   {"int", "totedge"},
                                   {"int", "totpoly"},
                                   {"int", "totloop"},
                                   {"char", "cd_flag"},
                                   {"char", "pad[7]"},
                                   {"void", "*key"}});
  b.add_struct("ListBase", {{"void", "*first"}, {"void", "*last"}});
  const int s_fmap = b.add_struct(
      "bFaceMap",
      {{"void", "*next"}, {"void", "*prev"}, {"char", "name[64]"}, {"char", "pad[8]"}});
  const int s_ob = b.add_struct("Object",
                                {{"ID", "id"},
                                 {"short", "type"},
                                 {"short", "pad[3]"},
                                 {"void", "*data"},
                                 {"ListBase", "fmaps"}});
  const int s_kb = b.add_struct("KeyBlock",
                                {{"void", "*next"},
                                 {"void", "*prev"},
                                 {"float", "pos"},
                                 {"float", "curval"},
                                 {"short", "type"},
                                 {"short", "relative"},
                                 {"short", "flag"},
                                 {"short", "pad"},
                                 {"int", "totelem"},
                                 {"char", "name[64]"},
                                 {"char", "vgroup[64]"},
                                 {"float", "slidermin"},
                                 {"float", "slidermax"},
                                 {"void", "*data"}});
  const int s_key = b.add_struct("Key",
                                 {{"ID", "id"},
                                  {"ListBase", "block"},
                                  {"short", "type"},
                                  {"short", "pad"},
                                  {"float", "ctime"}});
  const int s_glob = b.add_struct("FileGlobal",
                                  {{"char", "subvstr[4]"},
                                   {"short", "subversion"},
                                   {"short", "minversion"},
                                   {"short", "minsubversion"},
                                   {"char", "build_hash[16]"}});

  auto P = [&](BytesOut &o, uint64_t v) -> BytesOut & {
    return ptr == 4 ? o.put<uint32_t>(uint32_t(v)) : o.put<uint64_t>(v);
  };
  auto layer = [&](BytesOut &o, int type, const char *name, uint64_t data) {
    o.put<int32_t>(type).put<int32_t>(0).put<int32_t>(0).put<int32_t>(0).fixed_str(name,
                                                                                   64);
    P(o, data);
  };

  BytesOut glob = b.out();
  glob.fixed_str("   1", 4).put<int16_t>(1).put<int16_t>(280).put<int16_t>(0);
  glob.fixed_str("abc", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  BytesOut me = b.out();
  me.zeros(size_t(2 * ptr)).fixed_str("MEQuadTri", 66).put<int16_t>(0).put<int32_t>(0);
  P(me, 0x100).put<int32_t>(5).put<int32_t>(0); /* vdata */
  P(me, 0x200).put<int32_t>(1).put<int32_t>(0); /* edata */
  P(me, 0x300).put<int32_t>(2).put<int32_t>(0); /* pdata */
  P(me, 0x400).put<int32_t>(3).put<int32_t>(0); /* ldata */
  me.put<int32_t>(totvert).put<int32_t>(6).put<int32_t>(2).put<int32_t>(7);
  me.put<uint8_t>(4).zeros(7); /* cd_flag: edge crease */
  P(me, 0x20);                 /* key */
  b.block("ME\0\0", s_mesh, 1, 0x10, me);

  BytesOut vl = b.out();
  layer(vl, 0, "", 0x110);     /* MVERT */
  layer(vl, 2, "", 0x120);     /* MDEFORMVERT */
  layer(vl, 10, "dup", 0x130); /* PROP_FLOAT */
  layer(vl, 36, "", 0x160);    /* MVERT_SKIN */
  layer(vl, 34, "", 0);        /* PAINT_MASK with null data */
  b.block("DATA", s_layer, 5, 0x100, vl);

  BytesOut skin = b.out();
  for (int i = 0; i < 5; i++) {
    skin.put<float>(float(i)).put<float>(10.0f + float(i)).put<float>(99.0f);
    skin.put<int32_t>(i == 0 ? 1 : i == 4 ? 2 : 0);
  }
  b.block("DATA", s_skin, 5, 0x160, skin);
  BytesOut el = b.out();
  layer(el, 3, "", 0x210);
  b.block("DATA", s_layer, 1, 0x200, el);
  BytesOut pl = b.out();
  layer(pl, 25, "", 0x310);
  layer(pl, 9, "", 0x320); /* FACEMAP */
  b.block("DATA", s_layer, 2, 0x300, pl);
  BytesOut fm = b.out();
  fm.put<int32_t>(7).put<int32_t>(0); /* stored order: triangle, quad */
  b.block("DATA", 0, 2, 0x320, fm);   /* raw, as Blender writes it */
  BytesOut ll = b.out();
  layer(ll, 26, "", 0x410);
  layer(ll, 16, "UVMap", 0x420);
  layer(ll, 10, "dup", 0x430);
  b.block("DATA", s_layer, 3, 0x400, ll);

  BytesOut verts = b.out();
  const uint8_t vflag[5] = {0, 1, 16, 0, 0};
  for (int i = 0; i < 5; i++) {
    verts.put<float>(float(i)).put<float>(float(i) * 2).put<float>(-0.0f);
    verts.put<int16_t>(0)
        .put<int16_t>(0)
        .put<int16_t>(0)
        .put<uint8_t>(vflag[i])
        .put<uint8_t>(0);
  }
  b.block("DATA", s_mvert, 5, 0x110, verts);

  BytesOut dverts = b.out();
  const int dv_count[5] = {1, 0, 0, 2, 0};
  const uint64_t dv_addr[5] = {0x140, 0, 0, 0x150, 0};
  for (int i = 0; i < 5; i++) {
    P(dverts, dv_addr[i]).put<int32_t>(dv_count[i]).put<int32_t>(0);
  }
  b.block("DATA", s_dv, 5, 0x120, dverts);
  BytesOut w0 = b.out();
  w0.put<int32_t>(0).put<float>(0.5f);
  b.block("DATA", s_dw, 1, 0x140, w0);
  BytesOut w3 = b.out();
  w3.put<int32_t>(0).put<float>(0.25f).put<int32_t>(1).put<float>(0.75f);
  b.block("DATA", s_dw, 2, 0x150, w3);

  BytesOut vdup = b.out();
  for (int i = 0; i < 5; i++) {
    vdup.put<float>(float(i));
  }
  b.block("DATA", s_prop, 5, 0x130, vdup);

  BytesOut edges = b.out();
  const int ev[6][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {1, 4}, {4, 2}};
  const uint8_t crease[6] = {0, 0, 255, 0, 0, 0};
  const int16_t eflag[6] = {4, 512, 0, 0, 0, 0};
  for (int i = 0; i < 6; i++) {
    edges.put<int32_t>(ev[i][0]).put<int32_t>(ev[i][1]).put<uint8_t>(crease[i]);
    edges.put<uint8_t>(0).put<int16_t>(eflag[i]);
  }
  b.block("DATA", s_medge, 6, 0x210, edges);

  BytesOut polys = b.out();
  polys.put<int32_t>(4).put<int32_t>(3).put<int16_t>(1).put<uint8_t>(0).put<uint8_t>(0);
  polys.put<int32_t>(0).put<int32_t>(4).put<int16_t>(0).put<uint8_t>(1).put<uint8_t>(0);
  b.block("DATA", s_mpoly, 2, 0x310, polys);

  BytesOut loops = b.out();
  const int lv[7][2] = {{0, 0}, {1, 1}, {2, 2}, {3, 3}, {1, 4}, {4, 5}, {2, 1}};
  for (auto &l : lv) {
    loops.put<int32_t>(l[0]).put<int32_t>(l[1]);
  }
  b.block("DATA", s_mloop, 7, 0x410, loops);

  BytesOut uvs = b.out();
  for (int i = 0; i < 7; i++) {
    uvs.put<float>(float(i) / 10.0f).put<float>(-float(i)).put<int32_t>(i == 2 ? 4 : 0);
  }
  b.block("DATA", s_uv, 7, 0x420, uvs);

  BytesOut ldup = b.out();
  for (int i = 0; i < 7; i++) {
    ldup.put<float>(100.0f + float(i));
  }
  b.block("DATA", s_prop, 7, 0x430, ldup);

  BytesOut key = b.out();
  key.zeros(size_t(2 * ptr)).fixed_str("KEKey", 66).put<int16_t>(0).put<int32_t>(0);
  P(key, 0x710);
  P(key, 0x720);
  key.put<int16_t>(0).put<int16_t>(0).put<float>(12.5f);
  b.block("KE\0\0", s_key, 1, 0x20, key);
  auto key_block = [&](uint64_t addr,
                       uint64_t next,
                       uint64_t prev,
                       const char *name,
                       float pos,
                       float val,
                       int type,
                       int flag,
                       uint64_t data) {
    BytesOut kb = b.out();
    P(kb, next);
    P(kb, prev);
    kb.put<float>(pos).put<float>(val).put<int16_t>(int16_t(type)).put<int16_t>(0);
    kb.put<int16_t>(int16_t(flag)).put<int16_t>(0).put<int32_t>(5);
    kb.fixed_str(name, 64).fixed_str("", 64).put<float>(0.0f).put<float>(1.0f);
    P(kb, data);
    b.block("DATA", s_kb, 1, addr, kb);
    BytesOut co = b.out();
    for (int i = 0; i < 5; i++) {
      co.put<float>(float(i)).put<float>(0.0f).put<float>(0.0f);
    }
    b.block("DATA", s_prop, 15, data, co);
  };
  key_block(0x710, 0x720, 0, "Basis", 0.0f, 0.0f, 0, 0, 0x730);
  key_block(0x720, 0, 0x710, "Smile", 0.25f, 0.5f, 3, 1, 0x740);

  auto object = [&](const char *name, int type, uint64_t addr, const char *fmap) {
    BytesOut ob = b.out();
    ob.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
    ob.put<int16_t>(int16_t(type)).zeros(6);
    P(ob, 0x10);
    P(ob, addr + 0x10);
    P(ob, addr + 0x10);
    b.block("OB\0\0", s_ob, 1, addr, ob);
    BytesOut f = b.out();
    P(f, 0);
    P(f, 0);
    f.fixed_str(fmap, 64).zeros(8);
    b.block("DATA", s_fmap, 1, addr + 0x10, f);
  };
  object("OBCurve", 2, 0x800, "NotMesh");
  object("OBTaken", 1, 0x900, "dup");
  object("OBQuadTri", 1, 0xA00, "Fm0");
  return b.build();
}

const mesh::Attribute *find(const mesh::Mesh &m, const char *name)
{
  for (const mesh::Attribute &a : m.attributes) {
    if (mesh::view(a.name) == name) {
      return &a;
    }
  }
  return nullptr;
}

template <typename T> bool equals(const ByteBuffer &buf, std::initializer_list<T> want)
{
  if (buf.size() != want.size() * sizeof(T)) {
    return false;
  }
  return memcmp(buf.data(), want.begin(), buf.size()) == 0;
}

template <typename T>
bool attr_equals(const mesh::Attribute *a, std::initializer_list<T> want)
{
  return a && equals<T>(a->data, want);
}

void check_legacy(Endian endian, int ptr)
{
  ByteBuffer bytes = make_legacy_mesh(endian, ptr);
  Result<BlendFile> f =
      BlendFile::from_bytes(BlendBytes{std::move(bytes), Compression::None});
  test_assert(f.is_ok());
  int32_t block = -1;
  for (int32_t b : f->id_blocks()) {
    if (f->blocks()[b].code == BlockCode::id('M', 'E')) {
      block = b;
    }
  }
  const mesh::Mesh m = mesh::export_mesh(*f, block);

  test_assert(mesh::view(m.name) == "QuadTri");
  test_assert(m.points == 5 && m.edges == 6 && m.faces == 2 && m.corners == 7);
  test_assert(m.has_topology);
  test_assert(equals<int32_t>(m.edge_verts, {0, 1, 1, 2, 2, 3, 3, 0, 1, 4, 4, 2}));
  /* The quad comes first after sorting by loopstart. */
  test_assert(equals<int32_t>(m.face_offsets, {0, 4, 7}));
  test_assert(equals<int32_t>(m.corner_verts, {0, 1, 2, 3, 1, 4, 2}));
  test_assert(equals<int32_t>(m.corner_edges, {0, 1, 2, 3, 4, 5, 1}));

  const mesh::Attribute *pos = find(m, "position");
  test_assert(pos && pos->type == mesh::AttrType::Float3 && pos->count == 5);
  test_assert(pos->as<float>()[3] == 1.0f && pos->as<float>()[4] == 2.0f);
  test_assert(std::signbit(pos->as<float>()[5]));

  test_assert(attr_equals<uint8_t>(find(m, ".select_vert"), {0, 1, 0, 0, 0}));
  test_assert(attr_equals<uint8_t>(find(m, ".hide_vert"), {0, 0, 1, 0, 0}));
  test_assert(find(m, ".select_edge") == nullptr);
  test_assert(find(m, ".select_poly") == nullptr);
  test_assert(find(m, ".hide_poly") == nullptr);
  test_assert(attr_equals<uint8_t>(find(m, "uv_seam"), {1, 0, 0, 0, 0, 0}));
  test_assert(attr_equals<uint8_t>(find(m, "sharp_edge"), {0, 1, 0, 0, 0, 0}));
  /* 255 as an unsigned byte is 1.0, and the layer exists because cd_flag says so. */
  test_assert(attr_equals<float>(find(m, "crease_edge"), {0, 0, 1.0f, 0, 0, 0}));
  test_assert(find(m, "bevel_weight_edge") == nullptr);
  /* Face attributes follow the sorted order: quad, then triangle. */
  test_assert(attr_equals<int32_t>(find(m, "material_index"), {0, 1}));
  test_assert(attr_equals<uint8_t>(find(m, "sharp_face"), {0, 1}));

  const mesh::Attribute *uv = find(m, "UVMap");
  test_assert(uv && uv->domain == mesh::Domain::Corner && uv->count == 7);
  test_assert(uv->as<float>()[4] == 0.2f && uv->as<float>()[5] == -2.0f);
  test_assert(attr_equals<uint8_t>(find(m, ".pn.UVMap"), {0, 0, 1, 0, 0, 0, 0}));
  test_assert(m.uv_names.size() == 1 && mesh::view(m.uv_active) == "UVMap");

  /* The corner layer keeps the name; the point layer is renamed. */
  const mesh::Attribute *dup = find(m, "dup");
  test_assert(dup && dup->domain == mesh::Domain::Corner &&
              dup->as<float>()[6] == 106.0f);
  const mesh::Attribute *renamed = find(m, "dup__DUPLICATE_point");
  test_assert(renamed && mesh::view(renamed->duplicate_of) == "dup");
  test_assert(m.warnings.size() == 2); /* face_order and duplicate_attribute_name */

  test_assert(m.has_weights);
  test_assert(equals<int32_t>(m.weight_offsets, {0, 1, 1, 1, 3, 3}));
  test_assert(equals<int32_t>(m.weight_group, {0, 0, 1}));
  test_assert(equals<float>(m.weight_value, {0.5f, 0.25f, 0.75f}));
  const mesh::Attribute *radius = find(m, "skin_modifier_radius");
  test_assert(radius && radius->type == mesh::AttrType::Float2);
  test_assert(radius->as<float>()[6] == 3.0f && radius->as<float>()[7] == 13.0f);
  test_assert(attr_equals<uint8_t>(find(m, "skin_modifier_root"), {1, 0, 0, 0, 0}));
  test_assert(attr_equals<uint8_t>(find(m, "skin_modifier_loose"), {0, 0, 0, 0, 1}));
  test_assert(find(m, ".sculpt_mask") == nullptr);

  /* Face maps follow the sorted face order (quad, triangle). */
  test_assert(attr_equals<uint8_t>(find(m, "Fm0"), {1, 0}));
  test_assert(attr_equals<uint8_t>(find(m, ".temp_face_map_7"), {0, 1}));
  test_assert(find(m, "NotMesh") == nullptr && find(m, "face_maps") == nullptr);

  test_assert(m.has_key && !m.key_relative && m.key_eval_time == 12.5f);
  test_assert(m.shape_keys.size() == 2);
  const mesh::ShapeKey &smile = m.shape_keys[1];
  test_assert(mesh::view(smile.name) == "Smile" &&
              mesh::view(smile.relative_to) == "Basis");
  test_assert(smile.mute && smile.interpolation == 3 && smile.frame == 25.0f);
  test_assert(smile.value == 0.5f);
  test_assert(reinterpret_cast<const float *>(smile.positions.data())[12] == 4.0f);
  test_assert(!m.shape_keys[0].mute && m.shape_keys[0].interpolation == 0);
  test_assert(m.unsupported.size() == 0);
}

/* A vertex count no file of this size could hold (on wasm32, times 12 it would wrap
 * size_t to 8 bytes) skips the mesh instead of allocating from it. */
void check_bad_counts()
{
  ByteBuffer bytes = make_legacy_mesh(Endian::Little, 8, 0x15555556);
  Result<BlendFile> f =
      BlendFile::from_bytes(BlendBytes{std::move(bytes), Compression::None});
  test_assert(f.is_ok());
  int32_t block = -1;
  for (int32_t b : f->id_blocks()) {
    if (f->blocks()[b].code == BlockCode::id('M', 'E')) {
      block = b;
    }
  }
  const mesh::Mesh m = mesh::export_mesh(*f, block);
  test_assert(m.points == 0 && m.attributes.size() == 0 && !m.has_topology);
  test_assert(m.warnings.size() == 1 && mesh::view(m.warnings[0].code) == "bad_count");
}

/* Collects what a document writes, for the buffer-mode check. */
class CaptureSink : public ByteSink {
public:
  util::Vector<uint8_t, 64> text_bytes, binary_bytes;
  void text(std::span<const uint8_t> b) override
  {
    for (uint8_t c : b) {
      text_bytes.append(c);
    }
  }
  void binary(std::span<const uint8_t> b) override
  {
    for (uint8_t c : b) {
      binary_bytes.append(c);
    }
  }
};

/* Buffer mode: each array starts at a 16-byte boundary with zero padding before it,
 * keeps the model's bytes, and the JSON names its offset and size. */
void check_buffer_mode()
{
  CaptureSink sink;
  BinaryOut binary(sink);
  mesh::JsonOptions opts;
  opts.max_items = 1; /* ignored in buffer mode */
  opts.buffer = &binary;
  const uint8_t flags[3] = {1, 0, 1};
  const float pos[3] = {1.5f, -2.0f, 0.25f};
  {
    JsonWriter w(&sink, false);
    w.begin_array();
    mesh::write_bulk(w, "bool", Prim::U8, 1, 3, flags, opts);
    mesh::write_bulk(w, "float3", Prim::F32, 3, 1, pos, opts);
    mesh::write_bulk(w, "int32", Prim::I32, 1, 0, nullptr, opts);
    w.end_array();
    w.finish();
  }
  const std::string_view text(reinterpret_cast<const char *>(sink.text_bytes.data()),
                              size_t(sink.text_bytes.size()));
  test_assert(text == R"([{"$t":"bool","n":3,"buffer":{"offset":0,"bytes":3}},)"
                      R"({"$t":"float3","n":1,"buffer":{"offset":16,"bytes":12}},)"
                      R"({"$t":"int32","n":0,"buffer":{"offset":32,"bytes":0}}])"
                      "\n");
  test_assert(binary.size() == 32 && sink.binary_bytes.size() == 32);
  test_assert(memcmp(sink.binary_bytes.data(), flags, 3) == 0);
  for (int i = 3; i < 16; i++) {
    test_assert(sink.binary_bytes[i] == 0);
  }
  test_assert(memcmp(sink.binary_bytes.data() + 16, pos, 12) == 0);
  for (int i = 28; i < 32; i++) {
    test_assert(sink.binary_bytes[i] == 0);
  }
}

mesh::Mesh model(int64_t faces, int64_t corners)
{
  mesh::Mesh m;
  m.faces = faces;
  m.corners = corners;
  return m;
}

void check_face_order()
{
  mesh::Mesh m = model(3, 9);
  const int32_t start[3] = {5, 0, 2};
  const int32_t size[3] = {4, 2, 3};
  util::Vector<int32_t, 16> order;
  int32_t off[4];
  mesh::rules::legacy_face_order(start, size, 3, 9, order, off, m);
  test_assert(order.size() == 3 && order[0] == 1 && order[1] == 2 && order[2] == 0);
  test_assert(off[0] == 0 && off[1] == 2 && off[2] == 5 && off[3] == 9);

  /* In order: offsets are the stored starts, and nothing is reordered. */
  const int32_t s2[2] = {0, 3};
  const int32_t z2[2] = {3, 3};
  mesh::rules::legacy_face_order(s2, z2, 2, 6, order, off, m);
  test_assert(order.size() == 0 && off[0] == 0 && off[1] == 3 && off[2] == 6);
}

void check_uv_rules()
{
  /* Two triangles; the active map "A" has both select layers, "B" only one. */
  mesh::Mesh m = model(2, 6);
  m.face_offsets = ByteBuffer(12);
  const int32_t off[3] = {0, 3, 6};
  memcpy(m.face_offsets.data(), off, 12);
  m.add(".vs.A", mesh::Domain::Corner, mesh::AttrType::Bool, 6, "test");
  mesh::Attribute &es =
      m.add(".es.A", mesh::Domain::Corner, mesh::AttrType::Bool, 6, "test");
  for (int i = 0; i < 3; i++) {
    es.as<uint8_t>()[i] = 1;
  }
  es.as<uint8_t>()[4] = 1;
  m.add(".vs.B", mesh::Domain::Corner, mesh::AttrType::Bool, 6, "test");
  m.add(".uv_seam", mesh::Domain::Edge, mesh::AttrType::Bool, 0, "test");
  m.add("uv_seam", mesh::Domain::Point, mesh::AttrType::Float, 0, "test");

  mesh::rules::merge_uv_select(m, "A");
  test_assert(find(m, ".vs.A") == nullptr && find(m, ".es.A") == nullptr);
  test_assert(find(m, ".vs.B") == nullptr);
  test_assert(find(m, ".uv_select_vert") && find(m, ".uv_select_edge"));
  test_assert(attr_equals<uint8_t>(find(m, ".uv_select_face"), {1, 0}));

  mesh::rules::rename_uv_seam(m);
  test_assert(find(m, ".uv_seam") == nullptr && find(m, "uv_seam.001") != nullptr);

  /* Without the active map's pair, every per-map layer is dropped and nothing is added.
   */
  mesh::Mesh n = model(1, 3);
  n.add(".vs.A", mesh::Domain::Corner, mesh::AttrType::Bool, 3, "test");
  mesh::rules::merge_uv_select(n, "A");
  test_assert(n.attributes.size() == 0);
}

} // namespace

int main()
{
  check_legacy(Endian::Little, 8);
  check_legacy(Endian::Big, 4);
  check_face_order();
  check_uv_rules();
  check_bad_counts();
  check_buffer_mode();
  return test_end();
}
