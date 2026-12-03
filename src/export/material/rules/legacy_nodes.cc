/* Node types Blender replaces or changes on load, other than the Principled BSDF and the
 * Noise texture: MixRGB, the RGB and HSV color nodes, Glossy, Velvet, Map Range storage,
 * socket identifiers, Normal Map, Bump, Math operand links, reroutes. */

#include "export/fields.h"
#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"
#include "export/material/sync.h"

namespace bx::material {

namespace {

bool is(const Node &n, std::string_view idname)
{
  return sv(n.idname) == idname;
}

/* Renames a socket of node `i` (name and identifier) if it exists. */
void rename(Tree &t, int i, bool output_side, const char *from, const char *to)
{
  rename_socket(t, i, output_side, from, to, to);
}

} // namespace

void rule_socket_id_delimiters(RuleContext &ctx)
{
  if (!before(ctx.f, 300, 43)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    for (int side = 0; side < 2; side++) {
      auto &list = side == 0 ? t.nodes[i].inputs : t.nodes[i].outputs;
      for (int s = 0; s < int(list.size()); s++) {
        const std::string_view name = sv(list[s].name);
        const std::string_view id = sv(list[s].identifier);
        if (id.size() > name.size() && id.substr(0, name.size()) == name &&
            id[name.size()] == '.')
        {
          util::string renamed = list[s].identifier;
          renamed[intptr_t(name.size())] = '_';
          const util::string old = list[s].identifier;
          rename_socket(t, i, side == 1, sv(old), sv(renamed), name);
        }
      }
    }
  }
}

void rule_map_range_storage(RuleContext &ctx)
{
  if (!before(ctx.f, 301, 6)) {
    return;
  }
  for (Node &n : ctx.tree.nodes) {
    if (!is(n, "ShaderNodeMapRange") || !n.stored.valid() ||
        exporter::get_ptr(n.stored, "storage").found())
    {
      continue;
    }
    const int64_t clamp = exporter::get_int(n.stored, "custom1");
    const int64_t interp = exporter::get_int(n.stored, "custom2");
    set_setting(n, "clamp", Value::boolean(clamp != 0));
    const char *w = enum_word("ShaderNodeMapRange", "interpolation_type", interp);
    set_setting(n, "interpolation_type", w ? Value::str(w) : Value::integer(interp));
    set_setting(n, "data_type", Value::str("float"));
  }
}

void rule_mix_rgb(RuleContext &ctx)
{
  if (!before(ctx.f, 304, 1)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (!is(t.nodes[i], "ShaderNodeMixRGB")) {
      continue;
    }
    rename(t, i, false, "Fac", "Factor_Float");
    rename(t, i, false, "Color1", "A_Color");
    rename(t, i, false, "Color2", "B_Color");
    rename(t, i, true, "Color", "Result_Color");
    Node &n = t.nodes[i];
    n.idname = ustr("ShaderNodeMix");
    const Value *clamp = find_setting(n, "use_clamp");
    const bool clamp_result = clamp && clamp->i != 0;
    remove_setting(n, "use_clamp");
    remove_setting(n, "use_alpha");
    set_setting(n, "data_type", Value::str("rgba"));
    set_setting(n, "factor_mode", Value::str("uniform"));
    set_setting(n, "clamp_factor", Value::boolean(true));
    set_setting(n, "clamp_result", Value::boolean(clamp_result));
  }
}

void rule_glossy(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 6)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (is(n, "ShaderNodeBsdfGlossy")) {
      n.idname = ustr("ShaderNodeBsdfAnisotropic");
    }
    if (!is(n, "ShaderNodeBsdfAnisotropic") && !is(n, "ShaderNodeBsdfGlass") &&
        !is(n, "ShaderNodeBsdfRefraction"))
    {
      continue;
    }
    /* The Sharp distribution (stored 1) became GGX with zero roughness. */
    const Value *d = find_setting(n, "distribution");
    if (!d || d->kind != Value::Kind::Int || d->i != 1) {
      continue;
    }
    set_setting(n, "distribution", Value::str("ggx"));
    remove_links(t, i, false, "Roughness");
    if (Socket *r = input(t.nodes[i], "Roughness")) {
      set_float(*r, 0.0f);
    }
  }
}

void rule_velvet(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 12)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (!is(t.nodes[i], "ShaderNodeBsdfVelvet")) {
      continue;
    }
    t.nodes[i].idname = ustr("ShaderNodeBsdfSheen");
    if (input(t.nodes[i], "Sigma")) {
      rename(t, i, false, "Sigma", "Roughness");
      set_setting(t.nodes[i], "distribution", Value::str("ashikhmin"));
    }
    t.nodes[i].known = true;
  }
}

void rule_reroute_storage(RuleContext &ctx)
{
  /* Gated on the missing storage, not on a version. Old reroutes could have lower-case
   * socket identifiers, which become `Input` and `Output` (keeping their links). */
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (!is(n, "NodeReroute") || n.inputs.size() == 0 || n.outputs.size() == 0 ||
        (n.stored.valid() && exporter::get_ptr(n.stored, "storage").found()))
    {
      continue;
    }
    set_setting(n, "socket_idname", Value::str(sv(n.inputs[0].idname)));
    const util::string in_id = n.inputs[0].identifier, in_name = n.inputs[0].name;
    const util::string out_id = n.outputs[0].identifier, out_name = n.outputs[0].name;
    rename_socket(t, i, false, sv(in_id), "Input", sv(in_name));
    rename_socket(t, i, true, sv(out_id), "Output", sv(out_name));
  }
}

void rule_mix_shader_identifier(RuleContext &ctx)
{
  if (!before(ctx.f, 404, 16)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (is(t.nodes[i], "ShaderNodeMixShader") && input(t.nodes[i], "Shader.001")) {
      rename_socket(t, i, false, "Shader.001", "Shader_001", "Shader");
    }
  }
}

void rule_color_nodes(RuleContext &ctx)
{
  if (!before(ctx.f, 500, 14)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    const std::string_view id = sv(t.nodes[i].idname);
    const bool combine_rgb = id == "ShaderNodeCombineRGB";
    const bool combine_hsv = id == "ShaderNodeCombineHSV";
    const bool separate_rgb = id == "ShaderNodeSeparateRGB";
    const bool separate_hsv = id == "ShaderNodeSeparateHSV";
    if (!combine_rgb && !combine_hsv && !separate_rgb && !separate_hsv) {
      continue;
    }
    const bool combine = combine_rgb || combine_hsv;
    const bool rgb = combine_rgb || separate_rgb;
    const char *const from[3] = {rgb ? "R" : "H", rgb ? "G" : "S", rgb ? "B" : "V"};
    const char *const to[3] = {"Red", "Green", "Blue"};
    for (int c = 0; c < 3; c++) {
      rename(t, i, !combine, from[c], to[c]);
    }
    if (combine_rgb) {
      rename(t, i, true, "Image", "Color");
    }
    if (separate_rgb) {
      rename(t, i, false, "Image", "Color");
    }
    Node &n = t.nodes[i];
    n.idname = ustr(combine ? "ShaderNodeCombineColor" : "ShaderNodeSeparateColor");
    n.settings.clear();
    set_setting(n, "mode", Value::str(rgb ? "rgb" : "hsv"));
  }
}

void rule_normal_map_base(RuleContext &ctx)
{
  if (!before(ctx.f, 500, 56)) {
    return;
  }
  for (Node &n : ctx.tree.nodes) {
    if (is(n, "ShaderNodeNormalMap")) {
      set_setting(n, "base", Value::str("displaced"));
    }
  }
}

void rule_noise_normalize(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 16)) {
    return;
  }
  for (Node &n : ctx.tree.nodes) {
    if (is(n, "ShaderNodeTexNoise")) {
      set_setting(n, "normalize", Value::boolean(true));
    }
  }
}

void rule_math_single_operand(RuleContext &ctx)
{
  if (!before(ctx.f, 281, 2)) {
    return;
  }
  static const char *const ONE_OPERAND[] = {"sqrt",
                                            "ceil",
                                            "sine",
                                            "round",
                                            "floor",
                                            "cosine",
                                            "arcsine",
                                            "tangent",
                                            "absolute",
                                            "fraction",
                                            "arccosine",
                                            "arctangent"};
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    const Value *op = find_setting(n, "operation");
    if (!is(n, "ShaderNodeMath") || !op || n.inputs.size() < 2) {
      continue;
    }
    bool one = false;
    for (const char *w : ONE_OPERAND) {
      one = one || op->is(w);
    }
    if (!one) {
      continue;
    }
    const util::string first = n.inputs[0].identifier, second = n.inputs[1].identifier;
    const int l = link_into(t, i, sv(second));
    if (link_into(t, i, sv(first)) < 0 && l >= 0) {
      const Link old = t.links[l];
      add_link(t, old.from_node, sv(old.from_socket), i, sv(first));
      remove_link(t, l);
    }
  }
}

void rule_bump_filter_width(RuleContext &ctx)
{
  if (!before(ctx.f, 404, 27)) {
    return;
  }
  for (Node &n : ctx.tree.nodes) {
    if (is(n, "ShaderNodeBump")) {
      if (Socket *s = input(n, "Filter Width")) {
        set_float(*s, 1.0f);
      }
    }
  }
}

} // namespace bx::material
