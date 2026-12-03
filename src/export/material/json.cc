#include "export/material/json.h"

#include "export/document.h"
#include "export/material/build.h"

namespace bx::material {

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

void id_ref(JsonWriter &w, const BlendFile &f, int64_t block)
{
  if (block < 0) {
    w.null();
  } else {
    write_id_ref(w, f, int32_t(block));
  }
}

void write_ramp(JsonWriter &w, const ColorRamp &r)
{
  w.begin_object();
  w.field("color_mode", r.color_mode);
  w.field("interpolation", r.interpolation);
  w.field("hue_interpolation", r.hue_interpolation);
  w.key("elements");
  w.begin_array();
  for (const RampElement &e : r.elements) {
    w.begin_object();
    w.key("position");
    w.value_f32(e.position);
    w.key("color");
    floats(w, e.color, 4);
    w.end_object();
  }
  w.end_array();
  w.end_object();
}

void write_curve(JsonWriter &w, const CurveMapping &c)
{
  w.begin_object();
  w.field("use_clip", c.use_clip);
  w.key("clip_min");
  floats(w, c.clip_min, 2);
  w.key("clip_max");
  floats(w, c.clip_max, 2);
  w.field("extend", c.extend);
  w.key("black_level");
  floats(w, c.black_level, 3);
  w.key("white_level");
  floats(w, c.white_level, 3);
  w.key("curves");
  w.begin_array();
  for (const auto &points : c.curves) {
    w.begin_array();
    for (const CurvePoint &p : points) {
      w.begin_object();
      w.key("location");
      floats(w, p.location, 2);
      w.field("handle_type", p.handle_type);
      w.end_object();
    }
    w.end_array();
  }
  w.end_array();
  w.end_object();
}

void write_value(JsonWriter &w, const BlendFile &f, const Tree *tree, const Value &v)
{
  switch (v.kind) {
  case Value::Kind::Null:
    w.null();
    break;
  case Value::Kind::Bool:
    w.value(v.i != 0);
    break;
  case Value::Kind::Int:
    w.value(v.i);
    break;
  case Value::Kind::Float:
    w.value_f32(float(v.d));
    break;
  case Value::Kind::Floats:
    floats(w, v.floats.data(), int(v.floats.size()));
    break;
  case Value::Kind::String:
    w.value(sv(v.s));
    break;
  case Value::Kind::IdRef:
    id_ref(w, f, v.i);
    break;
  case Value::Kind::Ramp:
    if (tree && v.i >= 0 && v.i < int64_t(tree->ramps.size())) {
      write_ramp(w, tree->ramps[v.i]);
    } else {
      w.null();
    }
    break;
  case Value::Kind::Curve:
    if (tree && v.i >= 0 && v.i < int64_t(tree->curves.size())) {
      write_curve(w, tree->curves[v.i]);
    } else {
      w.null();
    }
    break;
  }
}

void write_socket_value(JsonWriter &w, const SocketValue &v)
{
  switch (v.kind) {
  case SocketValue::Kind::None:
    w.null();
    break;
  case SocketValue::Kind::Float:
    w.value_f32(v.v[0]);
    break;
  case SocketValue::Kind::Int:
    w.value(v.i);
    break;
  case SocketValue::Kind::Bool:
    w.value(v.i != 0);
    break;
  case SocketValue::Kind::Floats:
    floats(w, v.v, v.n);
    break;
  case SocketValue::Kind::String:
    w.value(sv(v.s));
    break;
  }
}

void write_sockets(JsonWriter &w, const char *key, const util::Vector<Socket, 4> &list)
{
  w.key(key);
  w.begin_array();
  for (const Socket &s : list) {
    w.begin_object();
    w.field("identifier", sv(s.identifier));
    w.field("name", sv(s.name));
    w.field("type", sv(s.idname));
    w.field("hide", s.hide);
    if (s.value.kind != SocketValue::Kind::None) {
      w.key("default_value");
      write_socket_value(w, s.value);
    }
    w.end_object();
  }
  w.end_array();
}

void write_settings(JsonWriter &w,
                    const BlendFile &f,
                    const Tree *tree,
                    std::span<const Setting> list)
{
  w.begin_object();
  for (const Setting &s : list) {
    w.key(sv(s.name));
    write_value(w, f, tree, s.value);
  }
  w.end_object();
}

void write_tree(JsonWriter &w, const BlendFile &f, const Tree &t)
{
  w.key("nodes");
  w.begin_array();
  for (const Node &n : t.nodes) {
    w.begin_object();
    w.field("name", sv(n.name));
    w.field("type", sv(n.idname));
    w.field("label", sv(n.label));
    w.key("parent");
    if (n.parent >= 0) {
      w.value(sv(t.nodes[n.parent].name));
    } else {
      w.null();
    }
    w.key("location_absolute");
    floats(w, n.location, 2);
    w.key("width");
    w.value_f32(n.width);
    w.field("mute", n.mute);
    w.field("hide", n.hide);
    write_sockets(w, "inputs", n.inputs);
    write_sockets(w, "outputs", n.outputs);
    w.key("properties");
    write_settings(
        w, f, &t, std::span<const Setting>(n.settings.data(), n.settings.size()));
    w.end_object();
  }
  w.end_array();
  w.key("links");
  w.begin_array();
  for (const Link &l : t.links) {
    w.begin_object();
    w.field("from_node", sv(t.nodes[l.from_node].name));
    w.field("from_socket", sv(l.from_socket));
    w.field("to_node", sv(t.nodes[l.to_node].name));
    w.field("to_socket", sv(l.to_socket));
    w.field("muted", l.muted);
    w.end_object();
  }
  w.end_array();
}

void write_warnings(JsonWriter &w, const util::Vector<Warning, 1> &list)
{
  w.key("warnings");
  w.begin_array();
  for (const Warning &x : list) {
    w.begin_object();
    w.field("code", sv(x.code));
    w.field("message", sv(x.message));
    w.end_object();
  }
  w.end_array();
}

void write_interface(JsonWriter &w, const NodeGroup &g)
{
  w.key("interface");
  w.begin_array();
  for (const InterfaceItem &it : g.interface) {
    w.begin_object();
    w.field("item_type", it.panel ? "panel" : "socket");
    w.field("name", sv(it.name));
    w.key("parent");
    if (it.parent >= 0) {
      w.value(sv(g.interface[it.parent].name));
    } else {
      w.null();
    }
    if (!it.panel) {
      w.field("in_out", it.is_output ? "output" : "input");
      w.field("identifier", sv(it.identifier));
      w.field("socket_type", sv(it.socket_type));
      w.field("description", sv(it.description));
      w.field("hide_value", it.hide_value);
      if (it.default_value.kind != SocketValue::Kind::None) {
        w.key("default_value");
        write_socket_value(w, it.default_value);
      }
      if (it.has_range) {
        w.key("min_value");
        w.value_f32(it.min_value);
        w.key("max_value");
        w.value_f32(it.max_value);
      }
    }
    w.end_object();
  }
  w.end_array();
}

} // namespace

void write_material_json(JsonWriter &w, const BlendFile &f, const Material &m)
{
  w.begin_object();
  w.field("name", sv(m.name));
  write_entry_library(w, f);
  w.field("grease_pencil", m.grease_pencil);
  w.key("settings");
  write_settings(
      w, f, nullptr, std::span<const Setting>(m.settings.data(), m.settings.size()));
  w.key("node_tree");
  if (m.has_tree) {
    w.begin_object();
    write_tree(w, f, m.tree);
    w.end_object();
  } else {
    w.null();
  }
  write_warnings(w, m.warnings);
  w.end_object();
}

void write_node_group_json(JsonWriter &w, const BlendFile &f, const NodeGroup &g)
{
  w.begin_object();
  w.field("name", sv(g.name));
  write_entry_library(w, f);
  write_interface(w, g);
  write_tree(w, f, g.tree);
  write_warnings(w, g.warnings);
  w.end_object();
}

void write_one_material(JsonWriter &w, const BlendFile &f, int32_t block)
{
  const FileFacts facts = file_facts(f);
  Material m;
  export_material(f, block, facts, m);
  write_material_json(w, f, m);
}

Status write_material_document(JsonWriter &w,
                               const BlendFile &f,
                               std::string_view file_label,
                               std::span<const std::string_view> names,
                               bool linked)
{
  util::Vector<int32_t, 16> chosen;
  if (Status st = choose(f, MATERIAL_KIND, names, chosen); !st.is_ok()) {
    return st;
  }
  const FileFacts facts = file_facts(f);
  begin_document(w, f, file_label);
  w.key("materials");
  w.begin_array();
  for (int32_t b : chosen) {
    Material m;
    export_material(f, b, facts, m);
    write_material_json(w, f, m);
  }
  util::Vector<LinkedEntry, 16> extra, extra_groups;
  if (linked) {
    linked_entries(f, MATERIAL_KIND, extra);
    linked_entries(f, NODE_GROUP_KIND, extra_groups);
  }
  for (const LinkedEntry &e : extra) {
    Material m;
    export_material(*e.file, e.block, file_facts(*e.file), m);
    write_material_json(w, *e.file, m);
  }
  w.end_array();
  util::Vector<int32_t, 16> groups;
  groups_for(
      f, std::span<const int32_t>(chosen.data(), chosen.size()), names.empty(), groups);
  w.key("node_groups");
  w.begin_array();
  for (int32_t b : groups) {
    NodeGroup g;
    export_node_group(f, b, facts, g);
    write_node_group_json(w, f, g);
  }
  for (const LinkedEntry &e : extra_groups) {
    if (is_shader_group(*e.file, e.block)) {
      NodeGroup g;
      export_node_group(*e.file, e.block, file_facts(*e.file), g);
      write_node_group_json(w, *e.file, g);
    }
  }
  w.end_array();
  write_linked(w, f, MATERIAL_KIND, names.empty());
  if (linked) {
    write_libraries(w, f);
  }
  w.end_object();
  return Status::ok();
}

} // namespace bx::material
