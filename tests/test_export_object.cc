/* Object and armature export on a synthetic 2.80-style file, in two byte orders and
 * pointer sizes. Expected values follow Blender 5.3, as checked by tests/oracle/scene on
 * the corpus. */

#include "blend/blend_file.h"
#include "export/armature/build.h"
#include "export/document.h"
#include "export/object/build.h"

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
 * Four objects and one armature, written by "2.80":
 * - "Root": an empty at (1,2,3), rotated 90 degrees about Z (XYZ euler), scale 2.
 * - "Child": an empty parented to Root at local (1,0,0), hidden in renders, with a
 *   Subsurf modifier ("Sub", viewport and render) and an Armature one ("Arm", render).
 * - "Rig": an armature object using "Bones", with a pose holding only Tip's channel
 *   (in bone group 1) and one bone group named "Layer 1" with custom colors.
 * - "Hand": an empty parented to bone Tip at local (0,0,1).
 * - Armature "Bones": Root (layer 1, no-scale flag, radii 0.3/0.2) and its connected
 *   child Tip (layers 1 and 3, no deform, head radius 0.5). Layers 1 and 3 are used and
 *   only layer 1 is shown.
 */
ByteBuffer make_file(Endian endian, int ptr)
{
  BlendBuilder b(endian, ptr, HeaderStyle::Legacy);
  b.set_version("280");
  b.add_struct("ID",
               {{"void", "*next"},
                {"void", "*prev"},
                {"char", "name[66]"},
                {"short", "flag"},
                {"int", "pad"}});
  b.add_struct("ListBase", {{"void", "*first"}, {"void", "*last"}});
  const int s_glob = b.add_struct("FileGlobal",
                                  {{"char", "subvstr[4]"},
                                   {"short", "subversion"},
                                   {"short", "minversion"},
                                   {"short", "minsubversion"},
                                   {"char", "build_hash[16]"}});
  const int s_ob = b.add_struct("Object",
                                {{"ID", "id"},
                                 {"void", "*adt"},
                                 {"short", "type"},
                                 {"short", "partype"},
                                 {"int", "par1"},
                                 {"int", "par2"},
                                 {"int", "par3"},
                                 {"char", "parsubstr[64]"},
                                 {"void", "*parent"},
                                 {"void", "*data"},
                                 {"void", "*pose"},
                                 {"float", "loc[3]"},
                                 {"float", "dloc[3]"},
                                 {"float", "size[3]"},
                                 {"float", "dscale[3]"},
                                 {"float", "rot[3]"},
                                 {"float", "drot[3]"},
                                 {"float", "quat[4]"},
                                 {"float", "dquat[4]"},
                                 {"float", "parentinv[4][4]"},
                                 {"short", "rotmode"},
                                 {"short", "restrictflag"},
                                 {"short", "transflag"},
                                 {"short", "totcol"},
                                 {"ListBase", "modifiers"},
                                 {"ListBase", "constraints"}});
  b.add_struct("ModifierData",
               {{"void", "*next"},
                {"void", "*prev"},
                {"int", "type"},
                {"int", "mode"},
                {"char", "name[64]"}});
  const int s_md =
      b.add_struct("SubsurfModifierData",
                   {{"ModifierData", "modifier"}, {"int", "levels"}, {"int", "pad"}});
  const int s_arm = b.add_struct(
      "bArmature",
      {{"ID", "id"}, {"ListBase", "bonebase"}, {"int", "layer_used"}, {"int", "layer"}});
  const int s_bone = b.add_struct("Bone",
                                  {{"void", "*next"},
                                   {"void", "*prev"},
                                   {"void", "*parent"},
                                   {"ListBase", "childbase"},
                                   {"char", "name[64]"},
                                   {"float", "arm_head[3]"},
                                   {"float", "arm_tail[3]"},
                                   {"float", "arm_mat[4][4]"},
                                   {"float", "arm_roll"},
                                   {"float", "length"},
                                   {"float", "dist"},
                                   {"float", "weight"},
                                   {"float", "rad_head"},
                                   {"float", "rad_tail"},
                                   {"int", "flag"},
                                   {"int", "layer"},
                                   {"short", "segments"},
                                   {"short", "pad"}});
  const int s_pose =
      b.add_struct("bPose", {{"ListBase", "chanbase"}, {"ListBase", "agroups"}});
  const int s_chan = b.add_struct("bPoseChannel",
                                  {{"void", "*next"},
                                   {"void", "*prev"},
                                   {"char", "name[64]"},
                                   {"void", "*bone"},
                                   {"int", "agrp_index"},
                                   {"short", "rotmode"},
                                   {"short", "pad"},
                                   {"float", "loc[3]"},
                                   {"float", "size[3]"},
                                   {"float", "eul[3]"},
                                   {"float", "quat[4]"},
                                   {"float", "chan_mat[4][4]"},
                                   {"float", "pose_mat[4][4]"},
                                   {"ListBase", "constraints"},
                                   {"void", "*custom"}});
  b.add_struct("ThemeWireColor",
               {{"char", "solid[4]"},
                {"char", "select[4]"},
                {"char", "active[4]"},
                {"short", "flag"},
                {"short", "pad"}});
  const int s_group = b.add_struct("bActionGroup",
                                   {{"void", "*next"},
                                    {"void", "*prev"},
                                    {"char", "name[64]"},
                                    {"int", "customCol"},
                                    {"int", "pad"},
                                    {"ThemeWireColor", "cs"}});

  auto P = [&](BytesOut &o, uint64_t v) -> BytesOut & {
    return ptr == 4 ? o.put<uint32_t>(uint32_t(v)) : o.put<uint64_t>(v);
  };
  auto id = [&](BytesOut &o, const char *name) {
    o.zeros(size_t(2 * ptr)).fixed_str(name, 66).put<int16_t>(0).put<int32_t>(0);
  };
  auto floats = [&](BytesOut &o, std::initializer_list<float> v) {
    for (float x : v) {
      o.put<float>(x);
    }
  };
  auto mat = [&](BytesOut &o, float tx, float ty, float tz) {
    floats(o, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, tx, ty, tz, 1});
  };

  BytesOut glob = b.out();
  glob.fixed_str("   1", 4).put<int16_t>(1).put<int16_t>(280).put<int16_t>(0);
  glob.fixed_str("abc", 16);
  b.block("GLOB", s_glob, 1, 0, glob);

  /* Armature and bones. */
  BytesOut arm = b.out();
  id(arm, "ARBones");
  P(arm, 0x1100);
  P(arm, 0x1100);
  arm.put<int32_t>(1 | 4).put<int32_t>(1);
  b.block("AR\0\0", s_arm, 1, 0x1000, arm);
  auto bone = [&](uint64_t addr,
                  uint64_t parent,
                  uint64_t child,
                  const char *name,
                  float y0,
                  float rad_head,
                  float rad_tail,
                  int flag,
                  int layer) {
    BytesOut o = b.out();
    P(o, 0);
    P(o, 0);
    P(o, parent);
    P(o, child);
    P(o, child);
    o.fixed_str(name, 64);
    floats(o, {0, y0, 0, 0, y0 + 1, 0});
    mat(o, 0, y0, 0);
    floats(o, {0, 1, 0.25f, 1, rad_head, rad_tail});
    o.put<int32_t>(flag).put<int32_t>(layer).put<int16_t>(1).put<int16_t>(0);
    b.block("DATA", s_bone, 1, addr, o);
  };
  bone(0x1100, 0, 0x1200, "Root", 0, 0.3f, 0.2f, 1 << 15, 1);
  bone(0x1200, 0x1100, 0, "Tip", 1, 0.5f, 0.1f, (1 << 4) | (1 << 12), 1 | 4);

  auto object = [&](uint64_t addr,
                    const char *name,
                    int type,
                    int partype,
                    const char *parsubstr,
                    uint64_t parent,
                    uint64_t data,
                    uint64_t pose,
                    std::initializer_list<float> loc,
                    std::initializer_list<float> rot,
                    float scale,
                    int restrict,
                    uint64_t modifiers_first,
                    uint64_t modifiers_last) {
    BytesOut o = b.out();
    id(o, name);
    P(o, 0);
    o.put<int16_t>(int16_t(type)).put<int16_t>(int16_t(partype));
    o.put<int32_t>(0).put<int32_t>(0).put<int32_t>(0).fixed_str(parsubstr, 64);
    P(o, parent);
    P(o, data);
    P(o, pose);
    floats(o, loc);
    floats(o, {0, 0, 0, scale, scale, scale, 1, 1, 1});
    floats(o, rot);
    floats(o, {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0});
    mat(o, 0, 0, 0);
    o.put<int16_t>(1).put<int16_t>(int16_t(restrict)).put<int16_t>(0).put<int16_t>(0);
    P(o, modifiers_first);
    P(o, modifiers_last);
    P(o, 0);
    P(o, 0);
    b.block("OB\0\0", s_ob, 1, addr, o);
  };
  const float half_pi = 1.57079632679f;
  object(0x2000, "OBRoot", 0, 0, "", 0, 0, 0, {1, 2, 3}, {0, 0, half_pi}, 2, 0, 0, 0);

  auto modifier = [&](uint64_t addr,
                      uint64_t next,
                      uint64_t prev,
                      int type,
                      int mode,
                      const char *name) {
    BytesOut o = b.out();
    P(o, next);
    P(o, prev);
    o.put<int32_t>(type).put<int32_t>(mode).fixed_str(name, 64);
    o.put<int32_t>(2).put<int32_t>(0);
    b.block("DATA", s_md, 1, addr, o);
  };
  object(0x2100,
         "OBChild",
         0,
         0,
         "",
         0x2000,
         0,
         0,
         {1, 0, 0},
         {0, 0, 0},
         1,
         4,
         0x2110,
         0x2120);
  modifier(0x2110, 0x2120, 0, 1, 3, "Sub");
  modifier(0x2120, 0, 0x2110, 8, 2, "Arm");

  /* DATA blocks belong to the ID block before them. */
  object(0x2200, "OBRig", 25, 0, "", 0, 0x1000, 0x2210, {0, 0, 0}, {0, 0, 0}, 1, 0, 0, 0);
  BytesOut pose = b.out();
  P(pose, 0x2220);
  P(pose, 0x2220);
  P(pose, 0x2230);
  P(pose, 0x2230);
  b.block("DATA", s_pose, 1, 0x2210, pose);
  BytesOut chan = b.out();
  P(chan, 0);
  P(chan, 0);
  chan.fixed_str("Tip", 64);
  P(chan, 0x1200);
  chan.put<int32_t>(1).put<int16_t>(0).put<int16_t>(0);
  floats(chan, {0, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0});
  mat(chan, 0, 0, 0);
  mat(chan, 0, 1, 0); /* pose_mat: the bone's head, unposed */
  P(chan, 0);
  P(chan, 0);
  P(chan, 0);
  b.block("DATA", s_chan, 1, 0x2220, chan);
  BytesOut group = b.out();
  P(group, 0);
  P(group, 0);
  group.fixed_str("Layer 1", 64).put<int32_t>(-1).put<int32_t>(0);
  const uint8_t solid[4] = {200, 10, 10, 255};
  group.raw(solid, 4).zeros(8).put<int16_t>(0).put<int16_t>(0);
  b.block("DATA", s_group, 1, 0x2230, group);
  object(0x2300, "OBHand", 0, 7, "Tip", 0x2200, 0, 0, {0, 0, 1}, {0, 0, 0}, 1, 0, 0, 0);
  return b.build();
}

bool near(float a, float b)
{
  return std::fabs(a - b) < 1e-5f;
}

bool translation_is(const exporter::Mat4 &m, float x, float y, float z)
{
  return near(m.m[3][0], x) && near(m.m[3][1], y) && near(m.m[3][2], z);
}

int32_t find_id(const BlendFile &f, std::string_view name)
{
  for (int32_t b : f.id_blocks()) {
    if (exporter::id_name(f, b) == name) {
      return b;
    }
  }
  return -1;
}

bool name_is(const util::string &s, const char *want)
{
  return strcmp(s.c_str(), want) == 0;
}

void test_objects(const BlendFile &f)
{
  object::Builder builder(f);
  const object::Object &root = builder.get(find_id(f, "Root"));
  test_assert(root.has_world && translation_is(root.world, 1, 2, 3));
  /* Rz(90) then scale 2: the X axis points along +Y with length 2. */
  test_assert(near(root.world.m[0][0], 0) && near(root.world.m[0][1], 2));

  const object::Object &child = builder.get(find_id(f, "Child"));
  test_assert(child.parent == find_id(f, "Root"));
  test_assert(child.has_world && translation_is(child.world, 1, 4, 3));
  test_assert(child.hide_render && !child.hide_viewport && !child.hide_select);
  test_assert(child.modifiers.size() == 2);
  if (child.modifiers.size() == 2) {
    test_assert(name_is(child.modifiers[0].name, "Sub"));
    test_assert(strcmp(child.modifiers[0].type, "subsurf") == 0);
    test_assert(child.modifiers[0].show_viewport && child.modifiers[0].show_render);
    test_assert(name_is(child.modifiers[1].name, "Arm"));
    test_assert(strcmp(child.modifiers[1].type, "armature") == 0);
    test_assert(!child.modifiers[1].show_viewport && child.modifiers[1].show_render);
  }

  /* The pose follows the bones: Root's missing channel is added first. */
  const object::Object &rig = builder.get(find_id(f, "Rig"));
  test_assert(rig.has_pose && rig.pose.size() == 2);
  if (rig.pose.size() == 2) {
    test_assert(name_is(rig.pose[0].name, "Root"));
    test_assert(name_is(rig.pose[1].name, "Tip"));
    /* One object uses the armature, so the group color goes to the bone. */
    test_assert(rig.pose[1].color.palette == 0);
  }

  /* Bone parent: the pose matrix moved to the bone's tail (length 1). */
  const object::Object &hand = builder.get(find_id(f, "Hand"));
  test_assert(hand.parent_type == 7 && name_is(hand.parent_bone, "Tip"));
  test_assert(hand.has_world && translation_is(hand.world, 0, 2, 1));
}

void test_armature(const BlendFile &f)
{
  const armature::Armature a = armature::export_armature(f, find_id(f, "Bones"));
  test_assert(a.bones.size() == 2);
  test_assert(a.collections.size() == 3);
  if (a.bones.size() != 2 || a.collections.size() != 3) {
    return;
  }
  const armature::Bone &root = a.bones[0];
  const armature::Bone &tip = a.bones[1];
  test_assert(name_is(root.name, "Root") && root.parent == -1);
  test_assert(name_is(tip.name, "Tip") && tip.parent == 0);
  test_assert(root.inherit_scale == 4); /* none_legacy */
  test_assert(root.use_deform && !tip.use_deform && tip.use_connect);
  /* Before 405.57 a connected bone's head radius is its parent's tail radius. */
  test_assert(near(root.head_radius, 0.3f) && near(tip.head_radius, 0.2f));

  test_assert(name_is(a.collections[0].name, "Layer 1") && a.collections[0].visible);
  test_assert(name_is(a.collections[1].name, "Layer 3") && !a.collections[1].visible);
  test_assert(name_is(a.collections[2].name, "Layer 1.001") && !a.collections[2].visible);
  test_assert(root.collections.size() == 1 && root.collections[0] == 0);
  test_assert(tip.collections.size() == 3);

  /* Custom group colors, stored as signed chars, read as unsigned bytes. */
  test_assert(tip.color.palette == -1);
  test_assert(near(tip.color.normal[0], 200.0f / 255.0f));
  test_assert(near(tip.color.normal[1], 10.0f / 255.0f));
  test_assert(root.color.palette == 0);
}

void run(Endian endian, int ptr)
{
  Result<BlendFile> f =
      BlendFile::from_bytes(BlendBytes{make_file(endian, ptr), Compression::None});
  test_assert(f.is_ok());
  if (!f.is_ok()) {
    return;
  }
  test_objects(*f);
  test_armature(*f);
}

} // namespace

int main()
{
  run(Endian::Little, 8);
  run(Endian::Big, 4);
  return test_end();
}
