#include "export/armature/build.h"

#include "export/armature/bones.h"
#include "export/fields.h"
#include "export/unique_name.h"
#include "format/aliases.h"

#include <algorithm>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace bx::armature {

using namespace exporter;

namespace {

constexpr int OB_ARMATURE = 25;
constexpr int BONE_CONNECTED = 1 << 4;
constexpr int BONE_HINGE = 1 << 9;
constexpr int BONE_NO_DEFORM = 1 << 12;
constexpr int BONE_NO_SCALE = 1 << 15;
constexpr int BONE_NO_LOCAL_LOCATION = 1 << 22;
constexpr int BONE_RELATIVE_PARENTING = 1 << 23;
constexpr int INHERIT_SCALE_NONE_LEGACY = 4;
constexpr int BONE_COLLECTION_VISIBLE = 1 << 0;
constexpr int IDP_STRING = 0;

util::string str(std::string_view s)
{
  util::string out;
  for (char c : s) {
    out += c;
  }
  return out;
}

void list_items(const BlendFile &f,
                const StructView &list,
                util::Vector<StructView, 16> &out)
{
  if (!list.valid()) {
    return;
  }
  ListIter it(f, list);
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    out.append(item);
  }
}

void read_color_bytes(const StructView &s, const char *name, float out[3])
{
  float v[3];
  if (get_floats(s, name, v, 3) == 3) {
    for (int i = 0; i < 3; i++) {
      /* Stored as `char`, meant as unsigned bytes. */
      out[i] = (v[i] < 0 ? v[i] + 256.0f : v[i]) / 255.0f;
    }
  }
}

BoneColor read_wire_color(int palette, const StructView &wire)
{
  BoneColor c;
  c.palette = palette;
  if (wire.valid()) {
    read_color_bytes(wire, "solid", c.normal);
    read_color_bytes(wire, "select", c.select);
    read_color_bytes(wire, "active", c.active);
  }
  return c;
}

Bone read_bone(const StructView &b, bool has_inherit_scale_mode)
{
  Bone out;
  out.name = str(get_str(b, "name"));
  get_floats(b, "arm_head", out.head, 3);
  get_floats(b, "arm_tail", out.tail, 3);
  out.roll = float(get_double(b, "arm_roll"));
  out.matrix = mat4_identity();
  get_floats(b, "arm_mat", &out.matrix.m[0][0], 16);
  out.length = float(get_double(b, "length"));
  const int64_t flag = get_int(b, "flag");
  out.use_deform = !(flag & BONE_NO_DEFORM);
  out.use_connect = (flag & BONE_CONNECTED) != 0;
  out.inherit_rotation = !(flag & BONE_HINGE);
  /* Before 2.81 a flag said "don't inherit scale"; Blender reads it as "none (legacy)".
   */
  out.inherit_scale = has_inherit_scale_mode   ? int(get_int(b, "inherit_scale_mode"))
                      : (flag & BONE_NO_SCALE) ? INHERIT_SCALE_NONE_LEGACY
                                               : 0;
  out.use_local_location = !(flag & BONE_NO_LOCAL_LOCATION);
  out.use_relative_parent = (flag & BONE_RELATIVE_PARENTING) != 0;
  out.envelope_distance = float(get_double(b, "dist"));
  out.envelope_weight = float(get_double(b, "weight"));
  out.head_radius = float(get_double(b, "rad_head"));
  out.tail_radius = float(get_double(b, "rad_tail"));
  out.bbone_segments = int(get_int(b, "segments", 1));
  out.color = read_bone_color(b);
  return out;
}

int find_bone(const Armature &a, std::string_view name)
{
  for (int i = 0; i < int(a.bones.size()); i++) {
    if (std::string_view(a.bones[i].name.c_str()) == name) {
      return i;
    }
  }
  return -1;
}

int add_collection(Armature &a, std::string_view name, bool visible)
{
  BoneCollection c;
  c.name = unique_name(name, [&](std::string_view n) {
    for (const BoneCollection &x : a.collections) {
      if (std::string_view(x.name.c_str()) == n) {
        return true;
      }
    }
    return false;
  });
  c.visible = visible;
  a.collections.append(std::move(c));
  return int(a.collections.size()) - 1;
}

/* A string ID property `name` of the armature, or "". */
std::string_view
string_property(const BlendFile &f, const StructView &arm, const char *name)
{
  const StructView id = get_struct(arm, "id");
  const Target props = id.valid() ? get_ptr(id, "properties") : Target();
  if (props.shape != Target::Shape::Structs) {
    return {};
  }
  const StructView data = get_struct(target_struct(f, props, 0), "data");
  util::Vector<StructView, 16> children;
  list_items(f, data.valid() ? get_struct(data, "group") : StructView(), children);
  for (const StructView &p : children) {
    if (get_str(p, "name") == name && get_int(p, "type") == IDP_STRING) {
      const StructView pd = get_struct(p, "data");
      return pd.valid() ? get_str(pd, "pointer") : std::string_view();
    }
  }
  return {};
}

/* Before 4.0: bone layers and pose bone groups, converted as Blender 4.0 converts them.
 */
void collections_from_layers(const BlendFile &f, const StructView &arm, Armature &a)
{
  const int64_t used = get_int(arm, "layer_used");
  const int64_t shown = get_int(arm, "layer");
  int layer_collection[32];
  for (int layer = 0; layer < 32; layer++) {
    layer_collection[layer] = -1;
    if (!(used & (int64_t(1) << layer))) {
      continue;
    }
    char key[32], name[160];
    snprintf(key, sizeof(key), "layer_name_%d", layer);
    const std::string_view custom = string_property(f, arm, key);
    if (!custom.empty()) {
      snprintf(name,
               sizeof(name),
               "Layer %d - %.*s",
               layer + 1,
               int(custom.size()),
               custom.data());
    } else {
      snprintf(name, sizeof(name), "Layer %d", layer + 1);
    }
    layer_collection[layer] =
        add_collection(a, name, (shown & (int64_t(1) << layer)) != 0);
  }
  util::Vector<BoneVisit, 64> bones;
  collect_bones(f, arm, bones);
  for (int i = 0; i < int(bones.size()) && i < int(a.bones.size()); i++) {
    const int64_t bits = get_int(bones[i].bone, "layer");
    for (int layer = 0; layer < 32; layer++) {
      if (layer_collection[layer] >= 0 && (bits & (int64_t(1) << layer))) {
        a.bones[i].collections.append(layer_collection[layer]);
      }
    }
  }

  /* Bone groups, per object using the armature, become hidden collections. */
  util::Vector<int32_t, 4> users;
  armature_users(f, a.block, users);
  for (int32_t ob : users) {
    const Target pose_t = get_ptr(id_view(f, ob), "pose");
    const StructView pose = target_struct(f, pose_t, 0);
    util::Vector<StructView, 16> groups;
    list_items(f, get_struct(pose, "agroups"), groups);
    util::Vector<int, 16> group_collection;
    for (const StructView &g : groups) {
      group_collection.append(add_collection(a, get_str(g, "name"), false));
    }
    util::Vector<StructView, 16> channels;
    list_items(f, get_struct(pose, "chanbase"), channels);
    for (const StructView &pc : channels) {
      const int64_t g = get_int(pc, "agrp_index") - 1;
      const int bone = find_bone(a, get_str(pc, "name"));
      if (g >= 0 && g < int64_t(group_collection.size()) && bone >= 0) {
        a.bones[bone].collections.append(group_collection[int(g)]);
      }
    }
  }
}

/* 4.0 on: the `collections` list; from 4.1 with a hierarchy over the list order. */
void collections_from_list(const BlendFile &f, const StructView &arm, Armature &a)
{
  util::Vector<StructView, 16> items;
  list_items(f, get_struct(arm, "collections"), items);
  for (const StructView &c : items) {
    BoneCollection bc;
    bc.name = str(get_str(c, "name"));
    bc.visible = (get_int(c, "flags") & BONE_COLLECTION_VISIBLE) != 0;
    a.collections.append(std::move(bc));
  }
  const int n = int(items.size());
  if (has_member(arm, "collection_root_count")) {
    int64_t roots = get_int(arm, "collection_root_count");
    if (roots <= 0) {
      /* Blender derives it: every collection before the first child is a root. */
      roots = n;
      for (const StructView &c : items) {
        if (get_int(c, "child_count") > 0) {
          roots = std::min<int64_t>(roots, get_int(c, "child_index"));
        }
      }
    }
    for (int i = 0; i < n; i++) {
      const int64_t first = get_int(items[i], "child_index");
      const int64_t count = get_int(items[i], "child_count");
      for (int64_t k = first; count > 0 && k < first + count && k < n; k++) {
        if (k >= roots && k != i && a.collections[int(k)].parent < 0) {
          a.collections[int(k)].parent = i;
        }
      }
    }
  }
  /* Members: each bone lists its collections in collection order. */
  for (int ci = 0; ci < n; ci++) {
    util::Vector<StructView, 16> members;
    list_items(f, get_struct(items[ci], "bones"), members);
    for (const StructView &m : members) {
      const Target bone_t = get_ptr(m, "bone");
      if (bone_t.shape != Target::Shape::Structs) {
        continue;
      }
      const int bone = find_bone(a, get_str(target_struct(f, bone_t, 0), "name"));
      if (bone >= 0 && !a.bones[bone].collections.contains(ci)) {
        a.bones[bone].collections.append(ci);
      }
    }
  }
}

/* Before 4.0, a bone group's color moves onto the bones when one object uses the
 * armature (with several, onto each object's pose bones instead). */
void colors_from_groups(const BlendFile &f, Armature &a)
{
  util::Vector<int32_t, 4> users;
  armature_users(f, a.block, users);
  if (users.size() != 1) {
    return;
  }
  const StructView pose = target_struct(f, get_ptr(id_view(f, users[0]), "pose"), 0);
  util::Vector<StructView, 16> channels;
  list_items(f, get_struct(pose, "chanbase"), channels);
  for (const StructView &pc : channels) {
    const int64_t g = get_int(pc, "agrp_index");
    const int bone = find_bone(a, get_str(pc, "name"));
    if (g > 0 && bone >= 0) {
      a.bones[bone].color = group_color(f, pose, g);
    }
  }
}

} // namespace

void Armature::warn(const char *code, const char *fmt, ...)
{
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  Warning w;
  w.code = util::string(code);
  w.message = util::string(buf);
  warnings.append(std::move(w));
}

BoneColor read_bone_color(const StructView &s)
{
  const StructView color = get_struct(s, "color");
  if (!color.valid()) {
    return {};
  }
  return read_wire_color(int(get_int(color, "palette_index")),
                         get_struct(color, "custom"));
}

bool colors_in_groups(const BlendFile &f)
{
  const int pchan = find_struct_any(f.sdna(), "bPoseChannel");
  return pchan >= 0 && !find_member_any(f.sdna(), pchan, "color");
}

void armature_users(const BlendFile &f, int32_t arm, util::Vector<int32_t, 4> &out)
{
  for (int32_t b : f.id_blocks()) {
    if (f.id_code(f.blocks()[b]) != BlockCode::id('O', 'B')) {
      continue;
    }
    const StructView ob = id_view(f, b);
    if (get_int(ob, "type") == OB_ARMATURE && get_id(ob, "data") == arm &&
        get_ptr(ob, "pose").shape == Target::Shape::Structs)
    {
      out.append(b);
    }
  }
}

BoneColor group_color(const BlendFile &f, const StructView &pose, int64_t index)
{
  util::Vector<StructView, 16> groups;
  list_items(f, get_struct(pose, "agroups"), groups);
  if (index < 1 || index > int64_t(groups.size())) {
    return {};
  }
  const StructView &g = groups[int(index - 1)];
  return read_wire_color(int(get_int(g, "customCol")), get_struct(g, "cs"));
}

Armature export_armature(const BlendFile &f, int32_t block)
{
  Armature a;
  a.block = block;
  a.name = str(id_name(f, block));
  const StructView arm = id_view(f, block);

  util::Vector<BoneVisit, 64> bones;
  collect_bones(f, arm, bones);
  const int bone_struct = find_struct_any(f.sdna(), "Bone");
  const bool has_mode =
      bone_struct >= 0 && find_member_any(f.sdna(), bone_struct, "inherit_scale_mode");
  for (const BoneVisit &v : bones) {
    Bone b = read_bone(v.bone, has_mode);
    b.parent = v.parent;
    a.bones.append(std::move(b));
  }

  /* Load-time rule for files before 405.57: a connected bone's envelope starts where its
   * parent's ends, so its head radius is the parent's tail radius. */
  if (f.header().version * 1000 + f.global().subversion < 405057) {
    for (Bone &b : a.bones) {
      if (b.parent >= 0 && b.use_connect) {
        b.head_radius = a.bones[b.parent].tail_radius;
      }
    }
  }

  if (has_member(arm, "collections")) {
    collections_from_list(f, arm, a);
  } else {
    collections_from_layers(f, arm, a);
  }
  if (colors_in_groups(f)) {
    colors_from_groups(f, a);
  }
  /* Blender looks the active collection up by name; one that isn't there is no active. */
  const std::string_view active = get_str(arm, "active_collection_name");
  for (int i = 0; !active.empty() && i < int(a.collections.size()); i++) {
    if (std::string_view(a.collections[i].name.c_str()) == active) {
      a.active_collection = i;
      break;
    }
  }
  return a;
}

} // namespace bx::armature
