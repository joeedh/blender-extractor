#include "export/mesh/model_json.h"

#include <cmath>

namespace bx::mesh {

namespace {

double load(Prim p, const uint8_t *src)
{
  switch (p) {
  case Prim::I8:
  case Prim::Char:
    return double(*reinterpret_cast<const int8_t *>(src));
  case Prim::U8:
  case Prim::Bool:
    return double(*src);
  case Prim::I16: {
    int16_t v;
    memcpy(&v, src, 2);
    return v;
  }
  case Prim::I32: {
    int32_t v;
    memcpy(&v, src, 4);
    return v;
  }
  case Prim::F32: {
    float v;
    memcpy(&v, src, 4);
    return v;
  }
  default:
    return 0;
  }
}

void put(JsonWriter &w, Prim p, const uint8_t *src)
{
  if (p == Prim::F32) {
    float v;
    memcpy(&v, src, 4);
    w.value_f32(v);
  } else {
    w.value(int64_t(load(p, src)));
  }
}

void write_str_or_null(JsonWriter &w, const char *key, const util::string &s)
{
  w.key(key);
  if (s.size() == 0) {
    w.null();
  } else {
    w.value(view(s));
  }
}

void write_names(JsonWriter &w,
                 const char *key,
                 const util::Vector<util::string, 4> &names)
{
  w.key(key);
  w.begin_array(true);
  for (const util::string &n : names) {
    w.value(view(n));
  }
  w.end_array();
}

} // namespace

void write_bulk(JsonWriter &w,
                const char *type_name,
                Prim prim,
                int comps,
                int64_t count,
                const void *data,
                const JsonOptions &opts)
{
  const uint8_t *bytes = static_cast<const uint8_t *>(data);
  const int esize = prim_bytes(prim);
  if (opts.buffer) {
    /* The model holds host-order values, which are little-endian on every platform
     * blendex builds for (x86-64, arm64, wasm32). */
    const size_t n = count > 0 ? size_t(count) * size_t(esize) * size_t(comps) : 0;
    const uint64_t at = opts.buffer->append({bytes, n});
    w.begin_object();
    w.field("$t", type_name);
    w.field("n", count);
    w.key("buffer");
    w.begin_object();
    w.field("offset", at);
    w.field("bytes", uint64_t(n));
    w.end_object();
    w.end_object();
    return;
  }
  int64_t head = count, tail = 0;
  if (opts.max_items >= 0 && count > opts.max_items) {
    tail = opts.max_items >= 16 ? 4 : 0;
    head = opts.max_items - tail;
  }
  w.begin_object();
  w.field("$t", type_name);
  w.field("n", count);
  w.key("data");
  w.begin_array(comps == 1);
  for (int64_t i = 0; i < count; i++) {
    if (i == head) {
      i = count - tail;
      if (i >= count) {
        break;
      }
    }
    const uint8_t *e = bytes + i * esize * comps;
    if (comps == 1) {
      put(w, prim, e);
      continue;
    }
    w.begin_array(true);
    for (int c = 0; c < comps; c++) {
      put(w, prim, e + c * esize);
    }
    w.end_array();
  }
  w.end_array();
  if (head + tail < count) {
    w.key("elided");
    w.begin_object();
    w.field("start", head);
    w.field("end", count - tail);
    w.end_object();
    constexpr int max_comps = 16;
    const int sc = comps < max_comps ? comps : max_comps;
    double lo[max_comps], hi[max_comps];
    bool any[max_comps] = {};
    for (int64_t i = 0; i < count; i++) {
      for (int c = 0; c < sc; c++) {
        const double v = load(prim, bytes + (i * comps + c) * esize);
        if (std::isnan(v)) {
          continue;
        }
        lo[c] = !any[c] || v < lo[c] ? v : lo[c];
        hi[c] = !any[c] || v > hi[c] ? v : hi[c];
        any[c] = true;
      }
    }
    w.key("stats");
    w.begin_object();
    for (int which = 0; which < 2; which++) {
      w.key(which == 0 ? "min" : "max");
      if (sc > 1) {
        w.begin_array(true);
      }
      for (int c = 0; c < sc; c++) {
        if (any[c]) {
          w.value(which == 0 ? lo[c] : hi[c]);
        } else {
          w.null();
        }
      }
      if (sc > 1) {
        w.end_array();
      }
    }
    w.end_object();
  }
  w.end_object();
}

void write_mesh_json(JsonWriter &w, const Mesh &m, const JsonOptions &opts)
{
  w.begin_object();
  w.field("name", view(m.name));
  if (m.library.size()) {
    w.field("library", view(m.library));
  }
  w.key("counts");
  w.begin_object();
  w.field("points", m.points);
  w.field("edges", m.edges);
  w.field("faces", m.faces);
  w.field("corners", m.corners);
  w.end_object();

  w.key("topology");
  if (m.has_topology) {
    w.begin_object();
    w.key("edge_verts");
    write_bulk(w, "int32x2", Prim::I32, 2, m.edges, m.edge_verts.data(), opts);
    w.key("face_offsets");
    write_bulk(w, "int32", Prim::I32, 1, m.faces + 1, m.face_offsets.data(), opts);
    w.key("corner_verts");
    write_bulk(w, "int32", Prim::I32, 1, m.corners, m.corner_verts.data(), opts);
    w.key("corner_edges");
    write_bulk(w, "int32", Prim::I32, 1, m.corners, m.corner_edges.data(), opts);
    w.end_object();
  } else {
    w.null();
  }

  w.key("attributes");
  w.begin_array();
  for (const Attribute &a : m.attributes) {
    const AttrTypeInfo &ti = attr_type_info(a.type);
    w.begin_object();
    w.field("name", view(a.name));
    w.field("domain", domain_name(a.domain));
    w.field("type", ti.name);
    if (a.internal()) {
      w.field("internal", true);
    }
    if (a.encoding.size()) {
      w.field("encoding", view(a.encoding));
    }
    if (a.duplicate_of.size()) {
      w.field("duplicate_of", view(a.duplicate_of));
    }
    w.key("data");
    write_bulk(w, ti.name, ti.prim, ti.comps, a.count, a.data.data(), opts);
    w.end_object();
  }
  w.end_array();

  w.key("uv_maps");
  w.begin_object();
  write_names(w, "names", m.uv_names);
  write_str_or_null(w, "active", m.uv_active);
  write_str_or_null(w, "render", m.uv_render);
  w.end_object();

  w.key("color_attributes");
  w.begin_object();
  write_names(w, "names", m.color_names);
  write_str_or_null(w, "active", m.color_active);
  write_str_or_null(w, "default", m.color_default);
  w.end_object();

  w.key("vertex_groups");
  w.begin_object();
  w.key("names");
  w.begin_array(true);
  for (const util::string &n : m.group_names) {
    w.value(view(n));
  }
  w.end_array();
  write_str_or_null(w, "active", m.group_active);
  w.key("weights");
  if (m.has_weights) {
    const int64_t total = int64_t(m.weight_group.size() / 4);
    w.begin_object();
    w.key("offsets");
    write_bulk(w, "int32", Prim::I32, 1, m.points + 1, m.weight_offsets.data(), opts);
    w.key("group");
    write_bulk(w, "int32", Prim::I32, 1, total, m.weight_group.data(), opts);
    w.key("weight");
    write_bulk(w, "float", Prim::F32, 1, total, m.weight_value.data(), opts);
    w.end_object();
  } else {
    w.null();
  }
  w.end_object();

  w.key("shape_keys");
  if (m.has_key) {
    static const char *const k_interp[] = {
        "linear", "cardinal", "bspline", "catmull_rom"};
    w.begin_object();
    w.field("relative", m.key_relative);
    w.key("eval_time");
    w.value_f32(m.key_eval_time);
    w.key("keys");
    w.begin_array();
    for (const ShapeKey &k : m.shape_keys) {
      w.begin_object();
      w.field("name", view(k.name));
      write_str_or_null(w, "relative_to", k.relative_to);
      w.key("value");
      w.value_f32(k.value);
      w.key("slider_min");
      w.value_f32(k.slider_min);
      w.key("slider_max");
      w.value_f32(k.slider_max);
      w.key("frame");
      w.value_f32(k.frame);
      w.field("mute", k.mute);
      if (k.interpolation >= 0 && k.interpolation < 4) {
        w.field("interpolation", k_interp[k.interpolation]);
      } else {
        w.field("interpolation", int64_t(k.interpolation));
      }
      write_str_or_null(w, "vertex_group", k.vertex_group);
      w.key("positions");
      write_bulk(w, "float3", Prim::F32, 3, k.count, k.positions.data(), opts);
      w.end_object();
    }
    w.end_array();
    w.end_object();
  } else {
    w.null();
  }

  w.key("multires");
  if (m.has_multires) {
    const Multires &mr = m.multires;
    const int64_t n = m.corners * mr.grid_size * mr.grid_size;
    w.begin_object();
    w.field("grid_size", mr.grid_size);
    w.key("displacements");
    write_bulk(w, "float3", Prim::F32, 3, n, mr.displacements.data(), opts);
    w.key("hidden");
    if (mr.has_hidden) {
      write_bulk(w, "bool", Prim::Bool, 1, n, mr.hidden.data(), opts);
    } else {
      w.null();
    }
    w.key("mask");
    if (mr.has_mask) {
      w.begin_object();
      w.field("grid_size", mr.mask_grid_size);
      w.key("data");
      const int64_t mn = m.corners * mr.mask_grid_size * mr.mask_grid_size;
      write_bulk(w, "float", Prim::F32, 1, mn, mr.mask.data(), opts);
      w.end_object();
    } else {
      w.null();
    }
    w.end_object();
  } else {
    w.null();
  }

  w.key("corner_normals");
  if (m.has_corner_normals) {
    write_bulk(w, "float3", Prim::F32, 3, m.corners, m.corner_normals.data(), opts);
  } else {
    w.null();
  }

  w.key("materials");
  w.begin_array(true);
  for (int i = 0; i < int(m.materials.size()); i++) {
    if (m.material_null[i]) {
      w.null();
    } else {
      w.value(view(m.materials[i]));
    }
  }
  w.end_array();

  w.key("unsupported");
  w.begin_array();
  for (const Unsupported &u : m.unsupported) {
    w.begin_object();
    w.field("source", view(u.source));
    w.field("type", view(u.type));
    if (u.struct_name.size()) {
      w.field("struct", view(u.struct_name));
    }
    if (u.name.size()) {
      w.field("name", view(u.name));
    }
    if (u.has_domain) {
      w.field("domain", domain_name(u.domain));
    }
    w.field("count", u.count);
    w.end_object();
  }
  w.end_array();

  w.key("warnings");
  w.begin_array();
  for (const Warning &x : m.warnings) {
    w.begin_object();
    w.field("code", view(x.code));
    w.field("message", view(x.message));
    w.end_object();
  }
  w.end_array();
  w.end_object();
}

} // namespace bx::mesh
