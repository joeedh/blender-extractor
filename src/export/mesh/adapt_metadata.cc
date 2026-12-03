/** \file Material slots, and which UV maps and color attributes are active. */

#include "export/mesh/adapt.h"

namespace bx::mesh {

namespace {

bool is_uv(const Attribute &a)
{
  return a.domain == Domain::Corner && a.type == AttrType::Float2 && !a.internal() &&
         a.duplicate_of.size() == 0;
}

bool is_color(const Attribute &a)
{
  return (a.domain == Domain::Point || a.domain == Domain::Corner) &&
         (a.type == AttrType::ColorFloat || a.type == AttrType::ColorByte) &&
         !a.internal() && a.duplicate_of.size() == 0;
}

/** The name of the layer of `type_name` whose index among its type is `which`. */
std::string_view layer_by_index(Ctx &c, const char *type_name, int which)
{
  for (const CdLayer &l : c.layers) {
    if (l.info && strcmp(l.info->name, type_name) == 0 && l.index_in_type == which) {
      return l.name;
    }
  }
  return {};
}

/** The first layer of `type_name`, which carries the active indices for its type. */
const CdLayer *first_layer(Ctx &c, const char *type_name, Domain d)
{
  for (const CdLayer &l : c.layers) {
    if (l.info && strcmp(l.info->name, type_name) == 0 && l.domain == d) {
      return &l;
    }
  }
  return nullptr;
}

void materials(Ctx &c)
{
  Mesh &m = c.out;
  const int64_t totcol = get_int(c.me, "totcol", 0);
  std::optional<FieldView> mat = c.me.field("mat");
  if (totcol <= 0 || !mat) {
    return;
  }
  const Target t = mat->deref();
  const int psize = c.f.header().pointer_size;
  for (int64_t i = 0; i < totcol; i++) {
    util::string name;
    bool null = true;
    if (t.found() && i < c.f.blocks()[t.block].length / psize) {
      const size_t at = t.offset + size_t(i * psize);
      const uint64_t old =
          psize == 8 ? c.f.reader().get<uint64_t>(at) : c.f.reader().get<uint32_t>(at);
      const Resolved r = c.f.resolve(old, t.owner, true);
      if (r.state == Resolved::State::Found) {
        const std::string_view full = c.f.id_name(c.f.blocks()[r.block]);
        name = make_string(full.size() >= 2 ? full.substr(2) : full);
        null = false;
      }
    }
    m.materials.append(std::move(name));
    m.material_null.append(null);
  }
}

/** The active (render) color layer by Blender's pre-4.0 search: an explicit flag on any
 * point then corner layer, else the active (render) index of float colors, then byte
 * colors, on points then corners. */
std::string_view legacy_color(Ctx &c, bool render)
{
  constexpr int k_flag_active = 1 << 5;
  constexpr int k_flag_render = 1 << 6;
  const int bit = render ? k_flag_render : k_flag_active;
  for (Domain d : {Domain::Point, Domain::Corner}) {
    std::string_view found;
    for (const CdLayer &l : c.layers) {
      if (l.domain == d && (l.flag & bit)) {
        found = l.name; /* the last flagged layer wins */
      }
    }
    if (!found.empty()) {
      return found;
    }
  }
  for (Domain d : {Domain::Point, Domain::Corner}) {
    for (const char *type : {"PROP_COLOR", "PROP_BYTE_COLOR"}) {
      if (const CdLayer *first = first_layer(c, type, d)) {
        const int want = render ? first->active_rnd : first->active;
        for (const CdLayer &l : c.layers) {
          if (l.domain == d && l.info == first->info && l.index_in_type == want) {
            return l.name;
          }
        }
      }
    }
  }
  return {};
}

} // namespace

void adapt_metadata(Ctx &c)
{
  Mesh &m = c.out;
  materials(c);

  if (c.mface) {
    return; /* the MFace adapter chose the UV map and color from the face layers */
  }
  /* UV maps: named in 5.x, else the active indices of the UV layers. */
  std::string_view active = get_str(c.me, "active_uv_map_attribute");
  std::string_view render = get_str(c.me, "default_uv_map_attribute");
  for (const char *type : {"MLOOPUV", "PROP_FLOAT2"}) {
    const CdLayer *first = first_layer(c, type, Domain::Corner);
    if (first && active.empty()) {
      active = layer_by_index(c, type, first->active);
    }
    if (first && render.empty()) {
      render = layer_by_index(c, type, first->active_rnd);
    }
  }
  m.uv_active = make_string(active);
  m.uv_render = make_string(render);

  /* Color attributes: named in 3.2+; files before 4.0 may rely on layer flags instead. */
  std::string_view cactive = get_str(c.me, "active_color_attribute");
  std::string_view cdefault = get_str(c.me, "default_color_attribute");
  if (c.version < 400) {
    cactive = cactive.empty() ? legacy_color(c, false) : cactive;
    cdefault = cdefault.empty() ? legacy_color(c, true) : cdefault;
  }
  m.color_active = make_string(cactive);
  m.color_default = make_string(cdefault);
}

void collect_names(Mesh &m)
{
  m.uv_names.clear();
  m.color_names.clear();
  for (const Attribute &a : m.attributes) {
    if (is_uv(a)) {
      m.uv_names.append(a.name);
    }
    if (is_color(a)) {
      m.color_names.append(a.name);
    }
  }
}

} // namespace bx::mesh
