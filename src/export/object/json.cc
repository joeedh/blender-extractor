#include "export/object/json.h"

#include "export/document.h"
#include "export/fields.h"
#include "export/names.h"

namespace bx::object {

using namespace exporter;

namespace {

void floats(JsonWriter &w, const float *v, int n)
{
  w.begin_array(true);
  for (int i = 0; i < n; i++) {
    w.value_f32(v[i]);
  }
  w.end_array();
}

void field_floats(JsonWriter &w, const char *key, const float *v, int n)
{
  w.key(key);
  floats(w, v, n);
}

void id_ref_or_null(JsonWriter &w, const BlendFile &f, int32_t block)
{
  if (block < 0) {
    w.null();
  } else {
    write_id_ref(w, f, block);
  }
}

void field_ref(JsonWriter &w, const BlendFile &f, const char *key, int32_t block)
{
  w.key(key);
  id_ref_or_null(w, f, block);
}

void name_or_number(JsonWriter &w, const char *key, const char *name, int number)
{
  w.key(key);
  if (name) {
    w.value(name);
  } else {
    w.value(number);
  }
}

void write_rotation(JsonWriter &w, const char *prefix, const Rotation &r)
{
  char key[64];
  snprintf(key, sizeof(key), "%srotation_euler", prefix);
  field_floats(w, key, r.euler, 3);
  snprintf(key, sizeof(key), "%srotation_quaternion", prefix);
  field_floats(w, key, r.quat, 4);
  if (prefix[0] == '\0') {
    const float aa[4] = {r.angle, r.axis[0], r.axis[1], r.axis[2]};
    field_floats(w, "rotation_axis_angle", aa, 4);
  }
}

void write_constraints(JsonWriter &w, const util::Vector<Constraint, 2> &list)
{
  w.key("constraints");
  w.begin_array();
  for (const Constraint &c : list) {
    w.begin_object();
    w.field("name", std::string_view(c.name.c_str()));
    name_or_number(w, "type", c.type, c.type_number);
    w.field("enabled", c.enabled);
    w.key("influence");
    w.value_f32(c.influence);
    w.end_object();
  }
  w.end_array();
}

void write_pose_bone(JsonWriter &w, const BlendFile &f, const PoseBone &b)
{
  w.begin_object();
  w.field("name", std::string_view(b.name.c_str()));
  name_or_number(
      w, "rotation_mode", rotation_mode_name(b.rotation.mode), b.rotation.mode);
  field_floats(w, "location", b.location, 3);
  write_rotation(w, "", b.rotation);
  field_floats(w, "scale", b.scale, 3);
  w.key("matrix_basis");
  write_matrix(w, b.basis);
  field_ref(w, f, "custom_shape", b.custom_shape);
  w.key("color");
  write_bone_color(w, b.color);
  write_constraints(w, b.constraints);
  w.end_object();
}

const char *instance_type_name(int bits)
{
  if (bits & (1 << 8)) {
    return "collection";
  }
  if (bits & (1 << 4)) {
    return "verts";
  }
  if (bits & (1 << 9)) {
    return "faces";
  }
  return "none";
}

} // namespace

void write_matrix(JsonWriter &w, const Mat4 &m)
{
  w.begin_array();
  for (int row = 0; row < 4; row++) {
    const float r[4] = {m.m[0][row], m.m[1][row], m.m[2][row], m.m[3][row]};
    floats(w, r, 4);
  }
  w.end_array();
}

void write_bone_color(JsonWriter &w, const BoneColor &c)
{
  w.begin_object();
  name_or_number(w, "palette", bone_palette_name(c.palette), c.palette);
  if (c.palette == -1) {
    w.key("custom");
    w.begin_object();
    field_floats(w, "normal", c.normal, 3);
    field_floats(w, "select", c.select, 3);
    field_floats(w, "active", c.active, 3);
    w.end_object();
  }
  w.end_object();
}

void write_object_json(JsonWriter &w, const BlendFile &f, const Object &o)
{
  w.begin_object();
  w.field("name", std::string_view(o.name.c_str()));
  write_entry_library(w, f);
  name_or_number(w, "type", object_type_name(o.type), o.type);

  w.key("data");
  if (o.data < 0) {
    w.null();
  } else {
    w.begin_object();
    w.field("kind", o.data_kind);
    field_ref(w, f, "name", o.data);
    w.end_object();
  }

  w.key("parent");
  if (o.parent < 0) {
    w.null();
  } else {
    w.begin_object();
    field_ref(w, f, "object", o.parent);
    name_or_number(
        w, "type", parent_type_name(o.parent_type, o.parent_object_type), o.parent_type);
    if (o.parent_type == 7) {
      w.field("bone", std::string_view(o.parent_bone.c_str()));
    } else if (o.parent_type == 5 || o.parent_type == 6) {
      w.key("vertices");
      w.begin_array(true);
      for (int i = 0; i < (o.parent_type == 5 ? 1 : 3); i++) {
        w.value(o.vertices[i]);
      }
      w.end_array();
    }
    w.end_object();
  }
  w.key("parent_inverse");
  write_matrix(w, o.parent_inverse);

  name_or_number(
      w, "rotation_mode", rotation_mode_name(o.rotation.mode), o.rotation.mode);
  field_floats(w, "location", o.location, 3);
  write_rotation(w, "", o.rotation);
  field_floats(w, "scale", o.scale, 3);
  field_floats(w, "delta_location", o.delta_location, 3);
  write_rotation(w, "delta_", o.delta_rotation);
  field_floats(w, "delta_scale", o.delta_scale, 3);
  w.key("matrix_basis");
  write_matrix(w, o.basis);
  w.key("matrix_world");
  if (o.has_world) {
    write_matrix(w, o.world);
  } else {
    w.null();
  }
  w.key("saved_world");
  if (o.has_saved_world) {
    write_matrix(w, o.saved_world);
  } else {
    w.null();
  }

  w.key("visibility");
  w.begin_object();
  w.field("viewport", !o.hide_viewport);
  w.field("render", !o.hide_render);
  w.field("select", !o.hide_select);
  w.end_object();
  w.field("instance_type", instance_type_name(o.instance_type));
  field_ref(w, f, "instance_collection", o.instance_collection);

  w.key("material_slots");
  w.begin_array();
  for (const MaterialSlot &s : o.material_slots) {
    w.begin_object();
    field_ref(w, f, "material", s.material);
    w.field("link", s.object_link ? "object" : "data");
    w.end_object();
  }
  w.end_array();

  w.key("modifiers");
  w.begin_array();
  for (const Modifier &m : o.modifiers) {
    w.begin_object();
    w.field("name", std::string_view(m.name.c_str()));
    name_or_number(w, "type", m.type, m.type_number);
    w.field("show_viewport", m.show_viewport);
    w.field("show_render", m.show_render);
    if (m.added_on_load) {
      w.field("added_on_load", true);
    }
    w.end_object();
  }
  w.end_array();
  write_constraints(w, o.constraints);
  w.field("animated", o.animated);

  w.key("pose");
  if (!o.has_pose) {
    w.null();
  } else {
    w.begin_array();
    for (const PoseBone &b : o.pose) {
      write_pose_bone(w, f, b);
    }
    w.end_array();
  }

  w.key("warnings");
  w.begin_array();
  for (const Warning &x : o.warnings) {
    w.begin_object();
    w.field("code", std::string_view(x.code.c_str()));
    w.field("message", std::string_view(x.message.c_str()));
    w.end_object();
  }
  w.end_array();
  w.end_object();
}

namespace {

constexpr IdKind COLLECTION_KIND = {{'G', 'R'}, "Collection", "collection"};
constexpr IdKind SCENE_KIND = {{'S', 'C'}, "Scene", "scene"};

/* The `objects` and `children` of a collection (or a scene's master collection). */
void write_members(JsonWriter &w, const BlendFile &f, const StructView &c)
{
  w.key("objects");
  w.begin_array();
  const StructView objects = get_struct(c, "gobject");
  if (objects.valid()) {
    ListIter it(f, objects);
    for (StructView co = it.next(); co.valid(); co = it.next()) {
      const int32_t ob = get_id(co, "ob");
      if (ob >= 0) {
        write_id_ref(w, f, ob);
      }
    }
  }
  w.end_array();
  w.key("children");
  w.begin_array();
  const StructView children = get_struct(c, "children");
  if (children.valid()) {
    ListIter it(f, children);
    for (StructView cc = it.next(); cc.valid(); cc = it.next()) {
      const int32_t child = get_id(cc, "collection");
      if (child >= 0) {
        write_id_ref(w, f, child);
      }
    }
  }
  w.end_array();
}

} // namespace

static void write_collection(JsonWriter &w, const BlendFile &f, int32_t b)
{
  const StructView c = id_view(f, b);
  w.begin_object();
  w.field("name", id_name(f, b));
  write_entry_library(w, f);
  write_members(w, f, c);
  const int64_t flag = get_int(c, "flag");
  w.field("hide_viewport", (flag & 1) != 0);
  w.field("hide_render", (flag & 8) != 0);
  float offset[3] = {0, 0, 0};
  get_floats(c, "instance_offset", offset, 3);
  field_floats(w, "instance_offset", offset, 3);
  w.end_object();
}

void write_collections(JsonWriter &w,
                       const BlendFile &f,
                       std::span<const LinkedEntry> extra)
{
  w.key("collections");
  w.begin_array();
  for (int32_t b : f.id_blocks()) {
    if (is_exportable(f, b, COLLECTION_KIND)) {
      write_collection(w, f, b);
    }
  }
  for (const LinkedEntry &e : extra) {
    write_collection(w, *e.file, e.block);
  }
  w.end_array();
}

void write_scenes(JsonWriter &w, const BlendFile &f)
{
  w.key("scenes");
  w.begin_array();
  for (int32_t b : f.id_blocks()) {
    if (!is_exportable(f, b, SCENE_KIND)) {
      continue;
    }
    w.begin_object();
    w.field("name", id_name(f, b));
    const Target master = get_ptr(id_view(f, b), "master_collection");
    if (master.shape == Target::Shape::Structs) {
      write_members(w, f, target_struct(f, master, 0));
    } else {
      w.key("objects");
      w.begin_array();
      w.end_array();
      w.key("children");
      w.begin_array();
      w.end_array();
    }
    w.end_object();
  }
  w.end_array();
}

Status write_object_document(JsonWriter &w,
                             const BlendFile &f,
                             std::string_view file_label,
                             std::span<const std::string_view> names,
                             bool linked)
{
  util::Vector<int32_t, 16> chosen;
  if (Status st = choose(f, OBJECT_KIND, names, chosen); !st.is_ok()) {
    return st;
  }
  begin_document(w, f, file_label);
  Builder builder(f);
  w.key("objects");
  w.begin_array();
  for (int32_t b : chosen) {
    write_object_json(w, f, builder.get(b));
  }
  util::Vector<LinkedEntry, 16> objects, collections;
  if (linked) {
    linked_entries(f, OBJECT_KIND, objects);
    linked_entries(f, COLLECTION_KIND, collections);
  }
  /* One builder per library file, in the order the files first appear. */
  util::Vector<const BlendFile *, 8> files;
  for (const LinkedEntry &e : objects) {
    bool seen = false;
    for (const BlendFile *x : files) {
      seen = seen || x == e.file;
    }
    if (!seen) {
      files.append(e.file);
    }
  }
  for (const BlendFile *lf : files) {
    Builder lib_builder(*lf);
    for (const LinkedEntry &e : objects) {
      if (e.file == lf) {
        write_object_json(w, *lf, lib_builder.get(e.block));
      }
    }
  }
  w.end_array();
  write_collections(
      w, f, std::span<const LinkedEntry>(collections.data(), collections.size()));
  write_scenes(w, f);
  write_linked(w, f, OBJECT_KIND, names.empty());
  if (linked) {
    write_libraries(w, f);
  }
  w.end_object();
  return Status::ok();
}

} // namespace bx::object
