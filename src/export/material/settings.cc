#include "export/material/settings.h"

#include "export/fields.h"
#include "export/idprops.h"
#include "export/material/decls.h"
#include "export/material/read.h"

namespace bx::material {

using namespace exporter;

namespace {

constexpr int MA_BM_SOLID = 0, MA_BM_BLEND = 5;
constexpr int MA_BS_SOLID = 1;
constexpr int MA_BL_HIDE_BACKFACE = 1 << 0;
constexpr int MA_BL_SS_REFRACTION = 1 << 1;
constexpr int MA_BL_CULL_BACKFACE = 1 << 2;
constexpr int MA_BL_TRANSLUCENCY = 1 << 3;
constexpr int MA_BL_LIGHTPROBE_VOLUME_DOUBLE_SIDED = 1 << 4;
constexpr int MA_BL_CULL_BACKFACE_SHADOW = 1 << 5;
constexpr int MA_BL_TRANSPARENT_SHADOW = 1 << 6;
constexpr int MA_BL_THICKNESS_FROM_SHADOW = 1 << 7;
constexpr int MA_THICKNESS_SLAB = 1;

void set_flag(int &flags, int bit, bool on)
{
  flags = on ? (flags | bit) : (flags & ~bit);
}

/* A Cycles setting kept as an ID property before 4.1, or `fallback`. */
int64_t
cycles_int(const BlendFile &f, const StructView &ma, const char *name, int64_t fallback)
{
  return idprop_int(idprop_path(f, ma, {"cycles", name})).value_or(fallback);
}

void add(Material &out, const char *name, Value v)
{
  Setting s;
  s.name = ustr(name);
  s.value = v;
  out.settings.append(s);
}

Value word(const char *prop, int value)
{
  const char *w = enum_word("Material", prop, value);
  return w ? Value::str(w) : Value::integer(value);
}

} // namespace

FileFacts file_facts(const BlendFile &f)
{
  FileFacts facts;
  int scenes = 0, eevee = 0, eevee_or_next = 0;
  for (int32_t b = 0; b < int32_t(f.blocks().size()); b++) {
    const BlockInfo &info = f.blocks()[b];
    if (!(info.code == BlockCode::id('S', 'C')) || info.library >= 0) {
      continue;
    }
    const StructView sce = id_view(f, b);
    const std::string_view engine = get_str(get_struct(sce, "r"), "engine");
    scenes++;
    eevee += engine == "BLENDER_EEVEE";
    eevee_or_next += engine == "BLENDER_EEVEE" || engine == "BLENDER_EEVEE_NEXT";
  }
  facts.all_eevee = scenes > 0 && eevee == scenes;
  facts.all_eevee_or_next = scenes > 0 && eevee_or_next == scenes;
  return facts;
}

StoredSettings read_settings_stored(const BlendFile &f,
                                    const StructView &ma,
                                    const FileFacts &facts,
                                    bool has_tree)
{
  StoredSettings s;
  s.diffuse[0] = float(get_double(ma, "r", 0.8));
  s.diffuse[1] = float(get_double(ma, "g", 0.8));
  s.diffuse[2] = float(get_double(ma, "b", 0.8));
  s.diffuse[3] = float(get_double(ma, "a", 1));
  s.specular[0] = float(get_double(ma, "specr", 1));
  s.specular[1] = float(get_double(ma, "specg", 1));
  s.specular[2] = float(get_double(ma, "specb", 1));
  s.metallic = float(get_double(ma, "metallic"));
  s.roughness = float(get_double(ma, "roughness"));
  s.spec = float(get_double(ma, "spec"));
  s.blend_method = int(get_int(ma, "blend_method"));
  s.blend_shadow = int(get_int(ma, "blend_shadow"));
  s.blend_flag = int(get_int(ma, "blend_flag")) & 0xff;
  s.alpha_threshold = float(get_double(ma, "alpha_threshold"));
  s.refraction_depth = float(get_double(ma, "refract_depth"));
  s.max_vertex_displacement = float(get_double(ma, "inflate_bounds"));
  s.pass_index = int(get_int(ma, "index"));
  s.line_priority = int(get_int(ma, "line_priority"));
  get_floats(ma, "line_col", s.line_color, 4);
  s.use_nodes = get_int(ma, "use_nodes") != 0;
  s.surface_render_method = int(get_int(ma, "surface_render_method"));
  s.displacement_method = int(get_int(ma, "displacement_method"));
  s.thickness_mode = int(get_int(ma, "thickness_mode"));
  s.volume_intersection_method = int(get_int(ma, "volume_intersection_method"));

  if (before(f, 281, 2) && (s.blend_method == 1 || s.blend_method == 2)) {
    /* Add and Multiply. */
    s.legacy_blend_mode = s.use_nodes;
    s.blend_method = MA_BM_BLEND;
  }
  if (before(f, 280, 53) && (!s.use_nodes || !has_tree || s.blend_method == MA_BM_SOLID))
  {
    s.blend_shadow = MA_BS_SOLID;
  }
  if (before(f, 401, 5)) {
    /* The transparent-shadow switch moved from Cycles and EEVEE's shadow mode into one
     * material flag. */
    const bool transparent = facts.all_eevee_or_next
                                 ? s.blend_shadow != MA_BS_SOLID
                                 : cycles_int(f, ma, "use_transparent_shadow", 1) != 0;
    set_flag(s.blend_flag, MA_BL_TRANSPARENT_SHADOW, transparent);
  }
  if (before(f, 401, 7) && !has_member(ma, "surface_render_method")) {
    s.surface_render_method = s.blend_method == MA_BM_BLEND ? 1 : 0;
  }
  if (before(f, 401, 9) && !has_member(ma, "displacement_method")) {
    s.displacement_method = int(cycles_int(f, ma, "displacement_method", 0));
  }
  if (before(f, 402, 24) && !has_member(ma, "thickness_mode")) {
    if (s.blend_flag & MA_BL_TRANSLUCENCY) {
      s.blend_flag |= MA_BL_THICKNESS_FROM_SHADOW;
    }
    if ((s.blend_flag & MA_BL_SS_REFRACTION) && s.use_nodes && has_tree) {
      s.thickness_mode = MA_THICKNESS_SLAB;
      s.thickness_from_depth = true;
    }
  }
  if (before(f, 402, 64) && facts.all_eevee) {
    set_flag(s.blend_flag, MA_BL_TRANSPARENT_SHADOW, s.blend_shadow != MA_BS_SOLID);
    s.surface_render_method = s.blend_method == MA_BM_BLEND ? 1 : 0;
  }
  if (before(f, 500, 107)) {
    /* The stored meaning of the light-probe double-sided flag was inverted in 5.0. */
    s.blend_flag ^= MA_BL_LIGHTPROBE_VOLUME_DOUBLE_SIDED;
  }
  return s;
}

void finish_settings(const StoredSettings &s, Material &out)
{
  out.settings.clear();
  add(out, "diffuse_color", Value::vec(s.diffuse, 4));
  add(out, "specular_color", Value::vec(s.specular, 3));
  add(out, "metallic", Value::real(s.metallic));
  add(out, "roughness", Value::real(s.roughness));
  add(out, "specular_intensity", Value::real(s.spec));
  add(out,
      "surface_render_method",
      word("surface_render_method", s.surface_render_method));
  /* Blender 5.3 derives the legacy blend mode from the render method. */
  add(out, "blend_method", Value::str(s.surface_render_method == 1 ? "blend" : "hashed"));
  add(out, "alpha_threshold", Value::real(s.alpha_threshold));
  add(out, "displacement_method", word("displacement_method", s.displacement_method));
  add(out, "thickness_mode", word("thickness_mode", s.thickness_mode));
  add(out,
      "volume_intersection_method",
      word("volume_intersection_method", s.volume_intersection_method));
  const int fl = s.blend_flag;
  add(out, "use_backface_culling", Value::boolean(fl & MA_BL_CULL_BACKFACE));
  add(out,
      "use_backface_culling_shadow",
      Value::boolean(fl & MA_BL_CULL_BACKFACE_SHADOW));
  add(out,
      "use_backface_culling_lightprobe_volume",
      Value::boolean(!(fl & MA_BL_LIGHTPROBE_VOLUME_DOUBLE_SIDED)));
  add(out, "use_transparent_shadow", Value::boolean(fl & MA_BL_TRANSPARENT_SHADOW));
  add(out, "use_transparency_overlap", Value::boolean(!(fl & MA_BL_HIDE_BACKFACE)));
  add(out, "use_raytrace_refraction", Value::boolean(fl & MA_BL_SS_REFRACTION));
  add(out, "use_sss_translucency", Value::boolean(fl & MA_BL_TRANSLUCENCY));
  add(out, "use_thickness_from_shadow", Value::boolean(fl & MA_BL_THICKNESS_FROM_SHADOW));
  add(out, "refraction_depth", Value::real(s.refraction_depth));
  add(out, "max_vertex_displacement", Value::real(s.max_vertex_displacement));
  add(out, "pass_index", Value::integer(s.pass_index));
  add(out, "line_color", Value::vec(s.line_color, 4));
  add(out, "line_priority", Value::integer(s.line_priority));
}

} // namespace bx::material
