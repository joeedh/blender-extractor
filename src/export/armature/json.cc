#include "export/armature/json.h"

#include "export/fields.h"
#include "export/names.h"
#include "export/object/json.h"

namespace bx::armature {

using namespace exporter;

namespace {

void floats(JsonWriter &w, const char *key, const float *v, int n)
{
  w.key(key);
  w.begin_array(true);
  for (int i = 0; i < n; i++) {
    w.value_f32(v[i]);
  }
  w.end_array();
}

void f32(JsonWriter &w, const char *key, float v)
{
  w.key(key);
  w.value_f32(v);
}

void write_bone(JsonWriter &w, const Armature &a, const Bone &b)
{
  w.begin_object();
  w.field("name", std::string_view(b.name.c_str()));
  w.key("parent");
  if (b.parent >= 0) {
    w.value(std::string_view(a.bones[b.parent].name.c_str()));
  } else {
    w.null();
  }
  floats(w, "head", b.head, 3);
  floats(w, "tail", b.tail, 3);
  f32(w, "roll", b.roll);
  w.key("matrix");
  object::write_matrix(w, b.matrix);
  f32(w, "length", b.length);
  w.field("use_deform", b.use_deform);
  w.field("use_connect", b.use_connect);
  w.field("inherit_rotation", b.inherit_rotation);
  const char *scale = inherit_scale_name(b.inherit_scale);
  w.key("inherit_scale");
  if (scale) {
    w.value(scale);
  } else {
    w.value(b.inherit_scale);
  }
  w.field("use_local_location", b.use_local_location);
  w.field("use_relative_parent", b.use_relative_parent);
  w.key("envelope");
  w.begin_object();
  f32(w, "distance", b.envelope_distance);
  f32(w, "weight", b.envelope_weight);
  f32(w, "head_radius", b.head_radius);
  f32(w, "tail_radius", b.tail_radius);
  w.end_object();
  w.field("bbone_segments", b.bbone_segments);
  w.key("collections");
  w.begin_array(true);
  for (int c : b.collections) {
    w.value(std::string_view(a.collections[c].name.c_str()));
  }
  w.end_array();
  w.key("color");
  object::write_bone_color(w, b.color);
  w.end_object();
}

} // namespace

void write_armature_json(JsonWriter &w, const BlendFile &f, const Armature &a)
{
  w.begin_object();
  w.field("name", std::string_view(a.name.c_str()));
  write_entry_library(w, f);
  w.key("bones");
  w.begin_array();
  for (const Bone &b : a.bones) {
    write_bone(w, a, b);
  }
  w.end_array();
  w.key("collections");
  w.begin_array();
  for (const BoneCollection &c : a.collections) {
    w.begin_object();
    w.field("name", std::string_view(c.name.c_str()));
    w.key("parent");
    if (c.parent >= 0) {
      w.value(std::string_view(a.collections[c.parent].name.c_str()));
    } else {
      w.null();
    }
    w.field("visible", c.visible);
    w.end_object();
  }
  w.end_array();
  w.key("active_collection");
  if (a.active_collection >= 0) {
    w.value(std::string_view(a.collections[a.active_collection].name.c_str()));
  } else {
    w.null();
  }
  w.key("warnings");
  w.begin_array();
  for (const Warning &x : a.warnings) {
    w.begin_object();
    w.field("code", std::string_view(x.code.c_str()));
    w.field("message", std::string_view(x.message.c_str()));
    w.end_object();
  }
  w.end_array();
  w.end_object();
}

Status write_armature_document(JsonWriter &w,
                               const BlendFile &f,
                               std::string_view file_label,
                               std::span<const std::string_view> names,
                               bool linked)
{
  util::Vector<int32_t, 16> chosen;
  if (Status st = choose(f, ARMATURE_KIND, names, chosen); !st.is_ok()) {
    return st;
  }
  begin_document(w, f, file_label);
  w.key("armatures");
  w.begin_array();
  for (int32_t b : chosen) {
    write_armature_json(w, f, export_armature(f, b));
  }
  util::Vector<LinkedEntry, 16> extra;
  if (linked) {
    linked_entries(f, ARMATURE_KIND, extra);
  }
  for (const LinkedEntry &e : extra) {
    write_armature_json(w, *e.file, export_armature(*e.file, e.block));
  }
  w.end_array();
  write_linked(w, f, ARMATURE_KIND, names.empty());
  if (linked) {
    write_libraries(w, f);
  }
  w.end_object();
  return Status::ok();
}

} // namespace bx::armature
