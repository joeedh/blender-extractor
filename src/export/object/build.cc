#include "export/object/build.h"

#include "export/armature/bones.h"
#include "export/armature/build.h"
#include "export/fields.h"
#include "export/names.h"
#include "export/object/rules.h"
#include "query/id_types.h"

#include "litestl/util/alloc.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace bx::object {

using namespace exporter;

namespace {

constexpr int OB_GPENCIL_LEGACY = 26;
constexpr int OB_GREASE_PENCIL = 30;
constexpr int OB_CURVES_LEGACY = 2;
constexpr int OB_EMPTY = 0;
constexpr int PARBONE = 7;
constexpr int PARVERT1 = 5;
constexpr int PARVERT3 = 6;
constexpr int CU_PATH = 1 << 3;
constexpr int BONE_RELATIVE_PARENTING = 1 << 23;
constexpr int CONSTRAINT_OFF = 1 << 9;
constexpr int MODE_REALTIME = 1 << 0;
constexpr int MODE_RENDER = 1 << 1;

util::string str(std::string_view s)
{
  util::string out;
  for (char c : s) {
    out += c;
  }
  return out;
}

Mat4 read_mat4(const StructView &s, std::string_view name, bool *found = nullptr)
{
  Mat4 m = mat4_identity();
  const int n = get_floats(s, name, &m.m[0][0], 16);
  if (found) {
    *found = n == 16;
  }
  return n == 16 ? m : mat4_identity();
}

void read3(const StructView &s, std::string_view name, float out[3])
{
  get_floats(s, name, out, 3);
}

/* Each item of ListBase member `name`. */
template <typename Fn> void each_item(const StructView &s, std::string_view name, Fn fn)
{
  const StructView list = get_struct(s, name);
  if (!list.valid()) {
    return;
  }
  ListIter it(s.file(), list);
  for (StructView item = it.next(); item.valid(); item = it.next()) {
    fn(item);
  }
}

/* The `ModifierData` (or `bConstraint` and so on) at the start of a list item. */
StructView base_of(const StructView &item, std::string_view base_member)
{
  const StructView base = get_struct(item, base_member);
  return base.valid() ? base : item;
}

Constraint read_constraint(const StructView &c)
{
  Constraint out;
  out.name = str(get_str(c, "name"));
  out.type_number = int(get_int(c, "type"));
  out.type = constraint_type_name(out.type_number);
  out.enabled = (get_int(c, "flag") & CONSTRAINT_OFF) == 0;
  out.influence = float(get_double(c, "enforce", 1.0));
  return out;
}

void read_constraints(const StructView &s, util::Vector<Constraint, 2> &out)
{
  each_item(
      s, "constraints", [&](const StructView &c) { out.append(read_constraint(c)); });
}

Rotation read_rotation(const StructView &s,
                       int mode,
                       const char *euler,
                       const char *quat,
                       const char *axis,
                       const char *angle)
{
  Rotation r;
  r.mode = mode;
  read3(s, euler, r.euler);
  get_floats(s, quat, r.quat, 4);
  read3(s, axis, r.axis);
  r.angle = float(get_double(s, angle, 0));
  return r;
}

void order_pose(const BlendFile &f, Object &o)
{
  if (o.data < 0 || f.id_code(f.blocks()[o.data]) != BlockCode::id('A', 'R')) {
    return;
  }
  util::Vector<armature::BoneVisit, 64> bones;
  armature::collect_bones(f, id_view(f, o.data), bones);
  util::Vector<PoseBone, 0> ordered;
  for (const armature::BoneVisit &v : bones) {
    const std::string_view name = get_str(v.bone, "name");
    PoseBone *found = nullptr;
    for (PoseBone &b : o.pose) {
      if (std::string_view(b.name.c_str()) == name) {
        found = &b;
        break;
      }
    }
    if (found) {
      ordered.append(std::move(*found));
    } else {
      PoseBone b;
      b.name = str(name);
      b.rotation.mode = 0;
      b.basis = mat4_identity();
      ordered.append(std::move(b));
    }
  }
  o.pose = std::move(ordered);
}

void read_pose(const BlendFile &f, const StructView &ob, Object &o)
{
  const Target pose = get_ptr(ob, "pose");
  if (pose.shape != Target::Shape::Structs) {
    return;
  }
  o.has_pose = true;
  const StructView pose_view = target_struct(f, pose, 0);
  /* Before 4.0, with several objects sharing the armature, Blender moves each bone
   * group's color onto that object's pose bones. */
  bool group_colors = false;
  if (o.data >= 0 && armature::colors_in_groups(f)) {
    util::Vector<int32_t, 4> users;
    armature::armature_users(f, o.data, users);
    group_colors = users.size() > 1;
  }
  each_item(pose_view, "chanbase", [&](const StructView &pc) {
    PoseBone b;
    b.name = str(get_str(pc, "name"));
    b.rotation = read_rotation(
        pc, int(get_int(pc, "rotmode")), "eul", "quat", "rotAxis", "rotAngle");
    read3(pc, "loc", b.location);
    read3(pc, "size", b.scale);
    b.basis = compose(b.location, rotation_matrix(b.rotation), b.scale);
    b.custom_shape = get_id(pc, "custom");
    b.color = group_colors
                  ? armature::group_color(f, pose_view, get_int(pc, "agrp_index"))
                  : armature::read_bone_color(pc);
    read_constraints(pc, b.constraints);
    o.pose.append(std::move(b));
  });
  order_pose(f, o);
}

void read_materials(const BlendFile &f, const StructView &ob, Object &o)
{
  const int64_t totcol = get_int(ob, "totcol");
  if (totcol <= 0 || totcol > 32767) {
    return;
  }
  const Target bits = get_ptr(ob, "matbits");
  const StructView data = o.data >= 0 ? id_view(f, o.data) : StructView();
  for (int64_t i = 0; i < totcol; i++) {
    MaterialSlot slot;
    if (bits.found() && i < f.blocks()[bits.block].length) {
      slot.object_link = f.reader().bytes()[bits.offset + size_t(i)] != 0;
    }
    if (slot.object_link) {
      slot.material = pointer_array_id(ob, "mat", i);
    } else if (data.valid() && i < get_int(data, "totcol")) {
      slot.material = pointer_array_id(data, "mat", i);
    }
    o.material_slots.append(slot);
  }
}

void read_modifiers(const StructView &ob, Object &o)
{
  each_item(ob, "modifiers", [&](const StructView &item) {
    const StructView md = base_of(item, "modifier");
    Modifier m;
    m.name = str(get_str(md, "name"));
    m.type_number = int(get_int(md, "type"));
    m.type = modifier_type_name(m.type_number);
    const int64_t mode = get_int(md, "mode");
    m.show_viewport = (mode & MODE_REALTIME) != 0;
    m.show_render = (mode & MODE_RENDER) != 0;
    if (!m.type) {
      o.warn("unknown_modifier",
             "modifier '%s' has type %d, which Blender 5.3 does not have",
             m.name.c_str(),
             m.type_number);
    }
    o.modifiers.append(std::move(m));
  });
}

/* Animation data that does something: an action, drivers or NLA tracks. */
bool is_animated(const BlendFile &f, const StructView &ob)
{
  const Target adt = get_ptr(ob, "adt");
  if (adt.shape != Target::Shape::Structs) {
    return false;
  }
  const StructView ad = target_struct(f, adt, 0);
  if (get_ptr(ad, "action").found()) {
    return true;
  }
  for (const char *list : {"drivers", "nla_tracks"}) {
    const StructView l = get_struct(ad, list);
    if (l.valid() && ListIter(f, l).next().valid()) {
      return true;
    }
  }
  return false;
}

Object read_object(const BlendFile &f, int32_t block)
{
  Object o;
  o.block = block;
  o.name = str(id_name(f, block));
  const StructView ob = id_view(f, block);

  o.type = int(get_int(ob, "type"));
  const Target data = get_ptr(ob, "data");
  if (data.found() && f.blocks()[data.block].code.is_id()) {
    o.data = data.block;
    o.data_kind = query::id_type_word(f.id_code(f.blocks()[data.block]));
  }
  if (o.type == OB_GPENCIL_LEGACY) {
    o.type = OB_GREASE_PENCIL;
    o.data_kind = "greasepencil";
    o.warn(
        "grease_pencil_legacy",
        "Blender 5.3 converts this legacy grease pencil object, and adds modifiers that "
        "are not listed here");
  }
  if (!object_type_name(o.type)) {
    o.warn("unknown_type", "object type %d is not one Blender 5.3 has", o.type);
  }

  o.parent = get_id(ob, "parent");
  if (o.parent >= 0) {
    const StructView par = id_view(f, o.parent);
    o.parent_type = int(get_int(ob, "partype") & 15);
    o.parent_object_type = int(get_int(par, "type"));
    if (o.parent_type == PARBONE) {
      o.parent_bone = str(get_str(ob, "parsubstr"));
    }
    o.vertices[0] = int(get_int(ob, "par1"));
    o.vertices[1] = int(get_int(ob, "par2"));
    o.vertices[2] = int(get_int(ob, "par3"));
  }
  o.parent_inverse = read_mat4(ob, "parentinv");

  const int mode = int(get_int(ob, "rotmode", 1));
  o.rotation = read_rotation(ob, mode, "rot", "quat", "rotAxis", "rotAngle");
  o.delta_rotation = read_rotation(ob, mode, "drot", "dquat", "drotAxis", "drotAngle");
  read3(ob, "loc", o.location);
  read3(ob, "dloc", o.delta_location);
  read3(ob, "size", o.scale);
  read3(ob, "dscale", o.delta_scale);
  const Mat3 rot = mul(rotation_matrix(o.delta_rotation), rotation_matrix(o.rotation));
  float loc[3], scale[3];
  for (int i = 0; i < 3; i++) {
    loc[i] = o.location[i] + o.delta_location[i];
    scale[i] = o.scale[i] * o.delta_scale[i];
  }
  o.basis = compose(loc, rot, scale);

  o.saved_world = read_mat4(ob, "obmat", &o.has_saved_world);

  const int64_t restrict = get_int(ob, "restrictflag");
  o.hide_viewport = (restrict & 1) != 0;
  o.hide_select = (restrict & 2) != 0;
  o.hide_render = (restrict & 4) != 0;

  o.instance_type = int(get_int(ob, "transflag") & ((1 << 4) | (1 << 8) | (1 << 9)));
  if (o.instance_type & (1 << 8)) {
    o.instance_collection = get_id(ob, "dup_group");
    /* Before 3.0.39, Blender clears the instance collection of non-empty objects. */
    const int v = f.header().version * 1000 + f.global().subversion;
    if (o.type != OB_EMPTY && v < 300039) {
      o.instance_collection = -1;
    }
  }

  read_materials(f, ob, o);
  read_modifiers(ob, o);
  read_constraints(ob, o.constraints);
  o.animated = is_animated(f, ob);
  read_pose(f, ob, o);

  if (get_ptr(ob, "proxy").found() || get_ptr(ob, "proxy_group").found()) {
    o.warn("proxy",
           "a proxy: Blender replaces it with a library override when it loads the file");
  }
  add_load_time_modifiers(f, ob, o);
  return o;
}

bool all_zero(const Mat4 &m)
{
  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < 4; r++) {
      if (m.m[c][r] != 0.0f) {
        return false;
      }
    }
  }
  return true;
}

/* Things Blender evaluates that blendex does not: animation, constraints, rigid bodies.
 */
bool evaluated_by_blender(const BlendFile &f, int32_t block)
{
  const StructView ob = id_view(f, block);
  const StructView list = get_struct(ob, "constraints");
  bool constrained = false;
  if (list.valid()) {
    ListIter it(f, list);
    constrained = it.next().valid();
  }
  return constrained || is_animated(f, ob) || get_ptr(ob, "rigidbody_object").found();
}

} // namespace

void Object::warn(const char *code, const char *fmt, ...)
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

struct Builder::Entry {
  Object ob;
  enum class World : uint8_t { Unsolved, Solving, Solved } world = World::Unsolved;
  bool not_evaluated = false; ///< Blender would evaluate something in the chain
};

Builder::Builder(const BlendFile &f) : f_(f)
{
}

Builder::~Builder()
{
  for (Entry *e : entries_.values()) {
    litestl::alloc::Delete(e);
  }
}

Builder::Entry &Builder::entry(int32_t block)
{
  if (Entry **found = entries_.lookup_ptr(block)) {
    return **found;
  }
  Entry *e = litestl::alloc::New<Entry>("object::Builder::Entry");
  e->ob = read_object(f_, block);
  entries_.add_overwrite(block, e);
  return *e;
}

const Object &Builder::get(int32_t block)
{
  solve_world(block);
  return entry(block).ob;
}

void Builder::solve_world(int32_t block)
{
  Entry &e = entry(block);
  if (e.world == Entry::World::Solved) {
    return;
  }
  Object &o = e.ob;
  if (e.world == Entry::World::Solving) {
    o.warn("parent_cycle", "the parent chain loops back to this object");
    return;
  }
  e.world = Entry::World::Solving;
  e.not_evaluated = evaluated_by_blender(f_, block);

  if (o.parent < 0) {
    o.world = o.basis;
    o.has_world = true;
    e.world = Entry::World::Solved;
    if (e.not_evaluated) {
      o.warn("not_evaluated", "animated or constrained; Blender may show another matrix");
    }
    return;
  }
  if (!f_.blocks()[o.parent].code.is_id() ||
      f_.id_code(f_.blocks()[o.parent]) != BlockCode::id('O', 'B'))
  {
    o.warn("bad_parent", "the parent is not an object");
    e.world = Entry::World::Solved;
    return;
  }
  solve_world(o.parent);
  Entry &pe = entry(o.parent);
  if (e.world == Entry::World::Solved) {
    return; /* reached through a cycle */
  }
  const Object &p = pe.ob;
  e.not_evaluated |= pe.not_evaluated;

  bool ok = p.has_world;
  Mat4 parent_mat = p.world;
  if (o.parent_type == PARVERT1 || o.parent_type == PARVERT3) {
    o.warn("vertex_parent", "a vertex parent needs the evaluated parent mesh");
    ok = false;
  } else if (o.parent_type == 0 && o.parent_object_type == OB_CURVES_LEGACY &&
             p.data >= 0 && (get_int(id_view(f_, p.data), "flag") & CU_PATH))
  {
    o.warn("path_parent", "a curve path parent needs the evaluated curve");
    ok = false;
  } else if (o.parent_type == PARBONE) {
    e.not_evaluated = true;
    ok = ok && bone_parent_matrix(o, parent_mat);
  }
  if (ok) {
    o.world = mul(mul(parent_mat, o.parent_inverse), o.basis);
    o.has_world = true;
    if (e.not_evaluated) {
      o.warn("not_evaluated",
             "animated, constrained or bone-parented; Blender may show another matrix");
    }
  }
  e.world = Entry::World::Solved;
}

bool Builder::bone_parent_matrix(Object &o, Mat4 &parent_mat)
{
  /* The parent bone's pose matrix, as saved, in the armature object's space. */
  const StructView par = id_view(f_, o.parent);
  const Target pose = get_ptr(par, "pose");
  StructView chan;
  if (pose.shape == Target::Shape::Structs) {
    each_item(target_struct(f_, pose, 0), "chanbase", [&](const StructView &pc) {
      if (!chan.valid() && get_str(pc, "name") == std::string_view(o.parent_bone.c_str()))
      {
        chan = pc;
      }
    });
  }
  /* Blender relinks channels to bones by name on load; the stored pointer is not used. */
  StructView bone;
  const int32_t arm = get_id(par, "data");
  if (chan.valid() && arm >= 0 && f_.id_code(f_.blocks()[arm]) == BlockCode::id('A', 'R'))
  {
    util::Vector<armature::BoneVisit, 64> bones;
    armature::collect_bones(f_, id_view(f_, arm), bones);
    for (const armature::BoneVisit &v : bones) {
      if (get_str(v.bone, "name") == std::string_view(o.parent_bone.c_str())) {
        bone = v.bone;
        break;
      }
    }
  }
  if (!bone.valid()) {
    o.warn(
        "bone_parent", "parent bone '%s' not found in the pose", o.parent_bone.c_str());
    return false;
  }
  Mat4 m;
  if (get_int(bone, "flag") & BONE_RELATIVE_PARENTING) {
    m = read_mat4(chan, "chan_mat");
  } else {
    m = read_mat4(chan, "pose_mat");
    /* Move to the tail (or along the bone by the head-tail factor, from 5.2). */
    const float factor =
        float(get_double(id_view(f_, o.block), "parent_bone_head_tail_factor", 1.0));
    const float len = float(get_double(bone, "length")) * factor;
    for (int r = 0; r < 3; r++) {
      m.m[3][r] += m.m[1][r] * len;
    }
  }
  if (all_zero(m)) {
    o.warn("pose_not_saved",
           "the parent bone's pose matrix was never computed in this file");
    return false;
  }
  parent_mat = mul(parent_mat, m);
  return true;
}

} // namespace bx::object
