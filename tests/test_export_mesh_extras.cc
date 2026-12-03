/* Mesh extras on synthetic files and hand-built models: MFace meshes (pre-2.63), multires
 * grids, corner normals and custom normal decoding, and big-endian ID codes. Expected
 * values follow Blender 5.3, as checked by tests/oracle. */

#include "blend/blend_file.h"
#include "export/mesh/build.h"
#include "export/mesh/normals.h"

#include "support/blend_builder.h"

#include "litestl/tests/test_util.h"

#include <cmath>
#include <cstring>

using namespace bx;
using bx::test::BlendBuilder;
using bx::test::BytesOut;
using bx::test::HeaderStyle;

test_init;

namespace {

/**
 * A 2.57 file with two meshes.
 *
 * "Tess" is stored as MFace only:
 * - verts 0..4; edges (0,1) (1,2) (2,3) (3,0) (1,4) (4,2); edge 2 has crease 255, and
 *   `cd_flag` is 0, as files before 2.65 have it;
 * - MFace 0 is the quad (0,1,2,3), smooth, material 0. MFace 1 is the triangle (1,4,2)
 *   (v4 = 0), flat, material 1;
 * - MTFace "UVMap": face f corner k has uv (f + k / 10, -k);
 * - MCol "Col": face f corner k stored as a = 255, r = 10f + k, g = 100, b = 200;
 * - face MDisps: grid 3 (level 2), face f corner k element e = (f, k, e).
 *
 * "Grid" is one quad stored with MPoly/MLoop, with corner MDisps (grid 3, corner k
 * element e = (k, e, -1)), a hidden bitmap on corner 1 (elements 0 and 8), and a
 * GridPaintMask (level 2, corner k element e = k + e / 10).
 *
 * In big-endian files the ID codes are written as Blender did there: `\0\0ME`.
 */
ByteBuffer make_old_file(Endian endian, int ptr)
{
  BlendBuilder b(endian, ptr, HeaderStyle::Legacy);
  b.set_version("257");
  const bool be = endian == Endian::Big;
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
  const int s_mface = b.add_struct("MFace",
                                   {{"int", "v1"},
                                    {"int", "v2"},
                                    {"int", "v3"},
                                    {"int", "v4"},
                                    {"short", "mat_nr"},
                                    {"char", "edcode"},
                                    {"char", "flag"}});
  const int s_mtface = b.add_struct("MTFace",
                                    {{"float", "uv[4][2]"},
                                     {"void", "*tpage"},
                                     {"char", "flag"},
                                     {"char", "transp"},
                                     {"short", "mode"},
                                     {"short", "tile"},
                                     {"short", "unwrap"}});
  const int s_mcol =
      b.add_struct("MCol", {{"char", "a"}, {"char", "r"}, {"char", "g"}, {"char", "b"}});
  const int s_mdisps = b.add_struct(
      "MDisps",
      {{"int", "totdisp"}, {"int", "pad"}, {"float", "(*disps)()"}, {"int", "*hidden"}});
  const int s_mask = b.add_struct("GridPaintMask",
                                  {{"float", "*data"}, {"int", "level"}, {"int", "pad"}});
  const int s_mpoly = b.add_struct("MPoly",
                                   {{"int", "loopstart"},
                                    {"int", "totloop"},
                                    {"short", "mat_nr"},
                                    {"char", "flag"},
                                    {"char", "_pad"}});
  const int s_mloop = b.add_struct("MLoop", {{"int", "v"}, {"int", "e"}});
  const int s_mesh = b.add_struct("Mesh",
                                  {{"ID", "id"},
                                   {"CustomData", "vdata"},
                                   {"CustomData", "edata"},
                                   {"CustomData", "fdata"},
                                   {"CustomData", "pdata"},
                                   {"CustomData", "ldata"},
                                   {"int", "totvert"},
                                   {"int", "totedge"},
                                   {"int", "totface"},
                                   {"int", "totpoly"},
                                   {"int", "totloop"},
                                   {"char", "cd_flag"},
                                   {"char", "pad[3]"}});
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
  auto mesh = [&](uint64_t addr,
                  const char *name,
                  uint64_t base,
                  const int counts[5],
                  const int nlayers[5]) {
    BytesOut me = b.out();
    me.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
    for (int i = 0; i < 5; i++) {
      P(me, nlayers[i] ? base + uint64_t(i + 1) * 0x100 : 0)
          .put<int32_t>(nlayers[i])
          .put<int32_t>(0);
    }
    for (int i = 0; i < 5; i++) {
      me.put<int32_t>(counts[i]);
    }
    me.put<uint8_t>(0).zeros(3);
    b.block(be ? "\0\0ME" : "ME\0\0", s_mesh, 1, addr, me);
  };

  BytesOut glob = b.out();
  glob.fixed_str("   0", 4).put<int16_t>(0).put<int16_t>(250).put<int16_t>(0);
  glob.fixed_str("", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  /* "Tess": vdata 0x1100, edata 0x1200, fdata 0x1300. */
  const int tess_counts[5] = {5, 6, 2, 0, 0};
  const int tess_layers[5] = {1, 1, 4, 0, 0};
  mesh(0x1000, "METess", 0x1000, tess_counts, tess_layers);
  BytesOut vl = b.out();
  layer(vl, 0, "", 0x1110);
  b.block("DATA", s_layer, 1, 0x1100, vl);
  BytesOut verts = b.out();
  const float co[5][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {2, 0.5f, 0}};
  for (auto &p : co) {
    verts.put<float>(p[0]).put<float>(p[1]).put<float>(p[2]);
    verts.put<int16_t>(0).put<int16_t>(0).put<int16_t>(0).put<uint8_t>(0).put<uint8_t>(0);
  }
  b.block("DATA", s_mvert, 5, 0x1110, verts);
  BytesOut el = b.out();
  layer(el, 3, "", 0x1210);
  b.block("DATA", s_layer, 1, 0x1200, el);
  BytesOut edges = b.out();
  const int ev[6][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {1, 4}, {4, 2}};
  for (int i = 0; i < 6; i++) {
    edges.put<int32_t>(ev[i][0]).put<int32_t>(ev[i][1]);
    edges.put<uint8_t>(i == 2 ? 255 : 0).put<uint8_t>(0).put<int16_t>(0);
  }
  b.block("DATA", s_medge, 6, 0x1210, edges);
  BytesOut fl = b.out();
  layer(fl, 4, "", 0x1310);
  layer(fl, 5, "UVMap", 0x1320);
  layer(fl, 6, "Col", 0x1330);
  layer(fl, 19, "", 0x1340);
  b.block("DATA", s_layer, 4, 0x1300, fl);
  BytesOut faces = b.out();
  faces.put<int32_t>(0).put<int32_t>(1).put<int32_t>(2).put<int32_t>(3);
  faces.put<int16_t>(0).put<uint8_t>(0).put<uint8_t>(1);
  faces.put<int32_t>(1).put<int32_t>(4).put<int32_t>(2).put<int32_t>(0);
  faces.put<int16_t>(1).put<uint8_t>(0).put<uint8_t>(0);
  b.block("DATA", s_mface, 2, 0x1310, faces);
  BytesOut tf = b.out();
  for (int f = 0; f < 2; f++) {
    for (int k = 0; k < 4; k++) {
      tf.put<float>(float(f) + float(k) / 10.0f).put<float>(-float(k));
    }
    P(tf, 0).put<uint8_t>(0).put<uint8_t>(0).put<int16_t>(0).put<int16_t>(0).put<int16_t>(
        0);
  }
  b.block("DATA", s_mtface, 2, 0x1320, tf);
  BytesOut mc = b.out();
  for (int f = 0; f < 2; f++) {
    for (int k = 0; k < 4; k++) {
      mc.put<uint8_t>(255)
          .put<uint8_t>(uint8_t(10 * f + k))
          .put<uint8_t>(100)
          .put<uint8_t>(200);
    }
  }
  b.block("DATA", s_mcol, 8, 0x1330, mc);
  BytesOut fd = b.out();
  for (int f = 0; f < 2; f++) {
    fd.put<int32_t>((f == 0 ? 4 : 3) * 9).put<int32_t>(0);
    P(fd, 0x1350 + uint64_t(f) * 0x10);
    P(fd, 0);
  }
  b.block("DATA", s_mdisps, 2, 0x1340, fd);
  for (int f = 0; f < 2; f++) {
    BytesOut d = b.out();
    for (int k = 0; k < (f == 0 ? 4 : 3); k++) {
      for (int e = 0; e < 9; e++) {
        d.put<float>(float(f)).put<float>(float(k)).put<float>(float(e));
      }
    }
    b.block("DATA", 0, (f == 0 ? 4 : 3) * 27, 0x1350 + uint64_t(f) * 0x10, d);
  }

  /* "Grid": vdata 0x2100, edata 0x2200, pdata 0x2400, ldata 0x2500. */
  const int grid_counts[5] = {4, 4, 0, 1, 4};
  const int grid_layers[5] = {1, 1, 0, 1, 3};
  mesh(0x2000, "MEGrid", 0x2000, grid_counts, grid_layers);
  BytesOut gvl = b.out();
  layer(gvl, 0, "", 0x2110);
  b.block("DATA", s_layer, 1, 0x2100, gvl);
  BytesOut gverts = b.out();
  for (int i = 0; i < 4; i++) {
    gverts.put<float>(co[i][0]).put<float>(co[i][1]).put<float>(co[i][2]);
    gverts.put<int16_t>(0).put<int16_t>(0).put<int16_t>(0).put<uint8_t>(0).put<uint8_t>(
        0);
  }
  b.block("DATA", s_mvert, 4, 0x2110, gverts);
  BytesOut gel = b.out();
  layer(gel, 3, "", 0x2210);
  b.block("DATA", s_layer, 1, 0x2200, gel);
  BytesOut gedges = b.out();
  for (int i = 0; i < 4; i++) {
    gedges.put<int32_t>(ev[i][0]).put<int32_t>(ev[i][1]).put<uint8_t>(0).put<uint8_t>(0);
    gedges.put<int16_t>(0);
  }
  b.block("DATA", s_medge, 4, 0x2210, gedges);
  BytesOut gpl = b.out();
  layer(gpl, 25, "", 0x2410);
  b.block("DATA", s_layer, 1, 0x2400, gpl);
  BytesOut gpoly = b.out();
  gpoly.put<int32_t>(0).put<int32_t>(4).put<int16_t>(0).put<uint8_t>(1).put<uint8_t>(0);
  b.block("DATA", s_mpoly, 1, 0x2410, gpoly);
  BytesOut gll = b.out();
  layer(gll, 26, "", 0x2510);
  layer(gll, 19, "", 0x2520);
  layer(gll, 35, "", 0x2530);
  b.block("DATA", s_layer, 3, 0x2500, gll);
  BytesOut gloops = b.out();
  for (int i = 0; i < 4; i++) {
    gloops.put<int32_t>(i).put<int32_t>(i);
  }
  b.block("DATA", s_mloop, 4, 0x2510, gloops);
  BytesOut gmd = b.out();
  for (int k = 0; k < 4; k++) {
    gmd.put<int32_t>(9).put<int32_t>(0);
    P(gmd, 0x2600 + uint64_t(k) * 0x10);
    P(gmd, k == 1 ? 0x2700 : 0);
  }
  b.block("DATA", s_mdisps, 4, 0x2520, gmd);
  for (int k = 0; k < 4; k++) {
    BytesOut d = b.out();
    for (int e = 0; e < 9; e++) {
      d.put<float>(float(k)).put<float>(float(e)).put<float>(-1.0f);
    }
    b.block("DATA", 0, 27, 0x2600 + uint64_t(k) * 0x10, d);
  }
  BytesOut hidden = b.out();
  hidden.put<uint32_t>(1u | (1u << 8));
  b.block("DATA", 0, 1, 0x2700, hidden);
  BytesOut gmask = b.out();
  for (int k = 0; k < 4; k++) {
    P(gmask, 0x2800 + uint64_t(k) * 0x10).put<int32_t>(2).put<int32_t>(0);
  }
  b.block("DATA", s_mask, 4, 0x2530, gmask);
  for (int k = 0; k < 4; k++) {
    BytesOut d = b.out();
    for (int e = 0; e < 9; e++) {
      d.put<float>(float(k) + float(e) / 10.0f);
    }
    b.block("DATA", 0, 9, 0x2800 + uint64_t(k) * 0x10, d);
  }
  return b.build();
}

const mesh::Attribute *attr(const mesh::Mesh &m, const char *name)
{
  for (const mesh::Attribute &a : m.attributes) {
    if (mesh::view(a.name) == name) {
      return &a;
    }
  }
  return nullptr;
}

int32_t block_named(const BlendFile &f, std::string_view name)
{
  for (int32_t b = 0; b < int32_t(f.blocks().size()); b++) {
    if (f.blocks()[b].code.is_id() && f.id_name(f.blocks()[b]) == name) {
      return b;
    }
  }
  return -1;
}

bool near(const float *v, float x, float y, float z);

/**
 * A mesh with three vertices at (i, 0, 0) and a Key whose reference block "Basis" holds
 * only two points, at (0, 10 + i, 0). Written as `version` (e.g. "249").
 */
ByteBuffer make_refkey_file(const char *version)
{
  BlendBuilder b(Endian::Little, 8, HeaderStyle::Legacy);
  b.set_version(version);
  b.add_struct("ID",
               {{"void", "*next"},
                {"void", "*prev"},
                {"char", "name[66]"},
                {"short", "flag"},
                {"int", "pad"}});
  b.add_struct("ListBase", {{"void", "*first"}, {"void", "*last"}});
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
  const int s_mesh = b.add_struct("Mesh",
                                  {{"ID", "id"},
                                   {"CustomData", "vdata"},
                                   {"int", "totvert"},
                                   {"int", "pad"},
                                   {"void", "*key"}});
  const int s_kb = b.add_struct("KeyBlock",
                                {{"void", "*next"},
                                 {"void", "*prev"},
                                 {"int", "totelem"},
                                 {"int", "pad"},
                                 {"char", "name[64]"},
                                 {"void", "*data"}});
  const int s_key = b.add_struct("Key",
                                 {{"ID", "id"},
                                  {"KeyBlock", "*refkey"},
                                  {"ListBase", "block"},
                                  {"short", "type"},
                                  {"short", "pad[3]"}});
  const int s_prop = b.add_struct("MFloatProperty", {{"float", "f"}});

  BytesOut me = b.out();
  me.zeros(16).fixed_str("MEKeyed", 66).put<int16_t>(0).put<int32_t>(0);
  me.put<uint64_t>(0x100).put<int32_t>(1).put<int32_t>(0);
  me.put<int32_t>(3).put<int32_t>(0).put<uint64_t>(0x200);
  b.block("ME\0\0", s_mesh, 1, 0x10, me);
  BytesOut vl = b.out();
  vl.put<int32_t>(0).put<int32_t>(0).put<int32_t>(0).put<int32_t>(0).fixed_str("", 64);
  vl.put<uint64_t>(0x110);
  b.block("DATA", s_layer, 1, 0x100, vl);
  BytesOut verts = b.out();
  for (int i = 0; i < 3; i++) {
    verts.put<float>(float(i)).put<float>(0.0f).put<float>(0.0f);
    verts.put<int16_t>(0).put<int16_t>(0).put<int16_t>(0).put<uint8_t>(0).put<uint8_t>(0);
  }
  b.block("DATA", s_mvert, 3, 0x110, verts);

  BytesOut key = b.out();
  key.zeros(16).fixed_str("KEKey", 66).put<int16_t>(0).put<int32_t>(0);
  key.put<uint64_t>(0x210).put<uint64_t>(0x210).put<uint64_t>(0x210);
  key.put<int16_t>(1).zeros(6);
  b.block("KE\0\0", s_key, 1, 0x200, key);
  BytesOut kb = b.out();
  kb.put<uint64_t>(0).put<uint64_t>(0).put<int32_t>(2).put<int32_t>(0);
  kb.fixed_str("Basis", 64).put<uint64_t>(0x220);
  b.block("DATA", s_kb, 1, 0x210, kb);
  BytesOut co = b.out();
  for (int i = 0; i < 2; i++) {
    co.put<float>(0.0f).put<float>(10.0f + float(i)).put<float>(0.0f);
  }
  b.block("DATA", s_prop, 6, 0x220, co);
  return b.build();
}

void check_refkey_positions()
{
  for (const char *version : {"249", "257"}) {
    ByteBuffer bytes = make_refkey_file(version);
    Result<BlendFile> opened =
        BlendFile::from_bytes(BlendBytes{std::move(bytes), Compression::None});
    test_assert(opened.is_ok());
    const int32_t block = block_named(*opened, "MEKeyed");
    test_assert(block >= 0);
    const mesh::Mesh m = mesh::export_mesh(*opened, block);
    const mesh::Attribute *pos = attr(m, "position");
    test_assert(pos && m.shape_keys.size() == 1);
    const float *p = pos->as<float>();
    if (strcmp(version, "249") == 0) {
      /* Before 2.50.7 the basis replaces the first two positions; the third stays. */
      test_assert(near(p + 0, 0, 10, 0) && near(p + 3, 0, 11, 0) && near(p + 6, 2, 0, 0));
    } else {
      test_assert(near(p + 0, 0, 0, 0) && near(p + 3, 1, 0, 0) && near(p + 6, 2, 0, 0));
    }
  }
}

void check_old_file(Endian endian, int ptr)
{
  ByteBuffer bytes = make_old_file(endian, ptr);
  Result<BlendFile> opened =
      BlendFile::from_bytes(BlendBytes{std::move(bytes), Compression::None});
  test_assert(opened.is_ok());
  const BlendFile &f = *opened;

  const int32_t tess_block = block_named(f, "METess");
  test_assert(tess_block >= 0);
  const mesh::Mesh m = mesh::export_mesh(f, tess_block);
  test_assert(m.faces == 2 && m.corners == 7);
  const int32_t *off = reinterpret_cast<const int32_t *>(m.face_offsets.data());
  const int32_t *cv = reinterpret_cast<const int32_t *>(m.corner_verts.data());
  const int32_t *ce = reinterpret_cast<const int32_t *>(m.corner_edges.data());
  const int32_t want_off[3] = {0, 4, 7};
  const int32_t want_cv[7] = {0, 1, 2, 3, 1, 4, 2};
  const int32_t want_ce[7] = {0, 1, 2, 3, 4, 5, 1};
  test_assert(memcmp(off, want_off, sizeof(want_off)) == 0);
  test_assert(memcmp(cv, want_cv, sizeof(want_cv)) == 0);
  test_assert(memcmp(ce, want_ce, sizeof(want_ce)) == 0);

  const mesh::Attribute *mi = attr(m, "material_index");
  test_assert(mi && mi->as<int32_t>()[0] == 0 && mi->as<int32_t>()[1] == 1);
  const mesh::Attribute *sharp = attr(m, "sharp_face");
  test_assert(sharp && sharp->as<uint8_t>()[0] == 0 && sharp->as<uint8_t>()[1] == 1);
  const mesh::Attribute *uv = attr(m, "UVMap");
  test_assert(uv && uv->domain == mesh::Domain::Corner && uv->count == 7);
  /* Corner 5 is the triangle's second corner: face 1, k = 1. */
  test_assert(uv->as<float>()[10] == 1.1f && uv->as<float>()[11] == -1.0f);
  test_assert(m.uv_active.size() == 0 && m.uv_render.size() == 0);
  const mesh::Attribute *col = attr(m, "Col");
  test_assert(col && col->type == mesh::AttrType::ColorByte);
  const uint8_t *c5 = col->as<uint8_t>() + 5 * 4;
  test_assert(c5[0] == 200 && c5[1] == 100 && c5[2] == 11 && c5[3] == 255);
  test_assert(m.color_active.size() == 0);
  /* The crease survives although cd_flag is 0: Blender sets it from the data. */
  const mesh::Attribute *crease = attr(m, "crease_edge");
  test_assert(crease && crease->as<float>()[2] == 1.0f);
  test_assert(m.unsupported.size() == 0);

  /* Face MDisps split into corner grids. */
  test_assert(m.has_multires && m.multires.grid_size == 3);
  const float *d = reinterpret_cast<const float *>(m.multires.displacements.data());
  /* Corner 6 = face 1, k = 2, element 4. */
  const float *e = d + (6 * 9 + 4) * 3;
  test_assert(e[0] == 1.0f && e[1] == 2.0f && e[2] == 4.0f);
  test_assert(!m.multires.has_hidden && !m.multires.has_mask);

  const int32_t grid_block = block_named(f, "MEGrid");
  test_assert(grid_block >= 0);
  const mesh::Mesh g = mesh::export_mesh(f, grid_block);
  test_assert(g.has_multires && g.multires.grid_size == 3);
  const float *gd = reinterpret_cast<const float *>(g.multires.displacements.data());
  const float *ge = gd + (2 * 9 + 5) * 3;
  test_assert(ge[0] == 2.0f && ge[1] == 5.0f && ge[2] == -1.0f);
  test_assert(g.multires.has_hidden);
  const uint8_t *h = g.multires.hidden.data();
  test_assert(h[9 + 0] == 1 && h[9 + 8] == 1 && h[9 + 1] == 0 && h[0] == 0);
  test_assert(g.multires.has_mask && g.multires.mask_grid_size == 3);
  const float *mask = reinterpret_cast<const float *>(g.multires.mask.data());
  test_assert(mask[3 * 9 + 2] == 3.2f);
  test_assert(g.unsupported.size() == 0);
}

/** A mesh model with one quad in the z = 0 plane, normal +z. */
mesh::Mesh flat_quad()
{
  mesh::Mesh m;
  m.points = 4;
  m.edges = 4;
  m.faces = 1;
  m.corners = 4;
  m.has_topology = true;
  const float co[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  mesh::Attribute &pos =
      m.add("position", mesh::Domain::Point, mesh::AttrType::Float3, 4, "test");
  memcpy(pos.data.data(), co, sizeof(co));
  const int32_t off[2] = {0, 4}, cv[4] = {0, 1, 2, 3}, ce[4] = {0, 1, 2, 3};
  const int32_t ev[8] = {0, 1, 1, 2, 2, 3, 3, 0};
  m.face_offsets = ByteBuffer(sizeof(off));
  memcpy(m.face_offsets.data(), off, sizeof(off));
  m.corner_verts = ByteBuffer(sizeof(cv));
  memcpy(m.corner_verts.data(), cv, sizeof(cv));
  m.corner_edges = ByteBuffer(sizeof(ce));
  memcpy(m.corner_edges.data(), ce, sizeof(ce));
  m.edge_verts = ByteBuffer(sizeof(ev));
  memcpy(m.edge_verts.data(), ev, sizeof(ev));
  return m;
}

bool near(const float *v, float x, float y, float z)
{
  return std::fabs(v[0] - x) < 1e-6f && std::fabs(v[1] - y) < 1e-6f &&
         std::fabs(v[2] - z) < 1e-6f;
}

void check_normals()
{
  {
    mesh::Mesh m = flat_quad();
    mesh::compute_corner_normals(m);
    test_assert(m.has_corner_normals);
    const float *n = reinterpret_cast<const float *>(m.corner_normals.data());
    for (int c = 0; c < 4; c++) {
      test_assert(near(n + c * 3, 0, 0, 1));
    }
  }
  {
    /* At corner 0 the fan frame is: normal +z, reference edge +x, other edge +y, both
     * reference angles about pi/2. A full first angle tilts the normal onto +x; a full
     * second angle then turns it onto +y; half the first angle gives 45 degrees. */
    mesh::Mesh m = flat_quad();
    mesh::Attribute &cn =
        m.add("custom_normal", mesh::Domain::Corner, mesh::AttrType::Int16x2, 4, "test");
    const int16_t values[8] = {32767, 0, 32767, 32767, 16384, 0, 0, 0};
    memcpy(cn.data.data(), values, sizeof(values));
    test_assert(mesh::has_custom_normals(m));
    mesh::compute_corner_normals(m);
    const float *n = reinterpret_cast<const float *>(m.corner_normals.data());
    test_assert(near(n + 0, 1, 0, 0));
    /* Corner 1 sits at (1,0,0): its reference edge points to vertex 2 (+y), its other
     * edge to vertex 0 (-x), so the second angle (pi/2) turns +y toward -x. */
    test_assert(near(n + 3, -1, 0, 0));
    /* Corner 2 at (1,1,0): reference edge to vertex 3 (-x). */
    const float h = std::sqrt(0.5f);
    test_assert(std::fabs(n[6] + h) < 1e-4f && std::fabs(n[7]) < 1e-6f &&
                std::fabs(n[8] - h) < 1e-4f);
    test_assert(near(n + 9, 0, 0, 1));
  }
  {
    /* No faces: nothing to compute. */
    mesh::Mesh m;
    m.points = 3;
    m.has_topology = true;
    mesh::compute_corner_normals(m);
    test_assert(!m.has_corner_normals);
  }
}

} // namespace

int main()
{
  check_old_file(Endian::Little, 8);
  check_old_file(Endian::Big, 4);
  check_normals();
  check_refkey_positions();
  return test_end();
}
