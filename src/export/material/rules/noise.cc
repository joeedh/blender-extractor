/* 4.1 merged the Musgrave texture into the Noise texture and changed what Noise's
 * Detail and Roughness mean. Old Noise nodes become fBM noise with Roughness clamped to
 * [0, 1]. Musgrave nodes become Noise nodes of the same fractal type; to keep their
 * output, Blender inserts collapsed Math nodes that rescale Detail, Roughness (from the
 * old Dimension) and the Fac output.
 *
 * This conversion finds links by walking the link list, keeping the last match, rather
 * than asking the socket. New nodes are placed in stored (parent-relative) coordinates,
 * which 4.4 converts later. */

#include "export/fields.h"
#include "export/material/decls.h"
#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"

#include <algorithm>
#include <cmath>

namespace bx::material {

namespace {

/* Musgrave and Noise fractal types, as stored. */
constexpr int64_t MULTIFRACTAL = 0, RIDGED = 1, HETERO = 4;

/* The last link in the list into input `id` of `node`, or -1. */
int last_link_into(const Tree &t, int node, std::string_view id)
{
  int found = -1;
  for (int i = 0; i < int(t.links.size()); i++) {
    if (t.links[i].to_node == node && sv(t.links[i].to_socket) == id) {
      found = i;
    }
  }
  return found;
}

/* Input `id` of node `n`'s value, or null. */
float *value_of(Tree &t, int n, std::string_view id)
{
  Socket *s = input(t.nodes[n], id);
  return s ? &s->value.v[0] : nullptr;
}

/* A collapsed node of the conversion, under node `near`'s parent, `dy` from it. */
int add_helper(Tree &t, int near, const char *idname, float dy)
{
  const float x = t.nodes[near].location[0], y = t.nodes[near].location[1] + dy;
  const int n = add_node(t, idname, x, y);
  t.nodes[n].parent = t.nodes[near].parent;
  t.nodes[n].hide = true;
  return n;
}

int add_math(Tree &t, int near, const char *operation, float dy)
{
  const int n = add_helper(t, near, "ShaderNodeMath", dy);
  set_setting(t.nodes[n], "operation", Value::str(operation));
  return n;
}

std::string_view in_id(const Tree &t, int n, int index)
{
  return sv(t.nodes[n].inputs[index].identifier);
}

void link_out(Tree &t, int from, int to, std::string_view to_socket)
{
  const util::string out = t.nodes[from].outputs[0].identifier;
  add_link(t, from, sv(out), to, to_socket);
}

/* Moves every link leaving node `n`'s Fac output to leave `to`'s first output instead,
 * the way Blender walks the list backwards: each moved link goes to the end. */
void move_fac_links(Tree &t, int n, int to)
{
  for (int i = int(t.links.size()) - 1; i >= 0; i--) {
    const Link l = t.links[i];
    if (l.from_node == n && sv(l.from_socket) == "Fac") {
      link_out(t, to, l.to_node, sv(l.to_socket));
      remove_link(t, i);
    }
  }
}

void update_noise(Tree &t)
{
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (sv(t.nodes[i].idname) != "ShaderNodeTexNoise") {
      continue;
    }
    set_setting(t.nodes[i], "noise_type", Value::str("fbm"));
    float *roughness = value_of(t, i, "Roughness");
    if (!roughness) {
      continue; /* from before Noise had Roughness */
    }
    const int l = last_link_into(t, i, "Roughness");
    if (l < 0) {
      *roughness = std::clamp(*roughness, 0.0f, 1.0f);
      continue;
    }
    const Link old = t.links[l];
    const int clamp = add_helper(t, i, "ShaderNodeClamp", -300.0f);
    set_setting(t.nodes[clamp], "clamp_type", Value::str("minmax"));
    set_float(*input(t.nodes[clamp], "Min"), 0.0f);
    set_float(*input(t.nodes[clamp], "Max"), 1.0f);
    remove_link(t, l);
    add_link(t, old.from_node, sv(old.from_socket), clamp, "Value");
    add_link(t, clamp, "Result", i, "Roughness");
  }
}

/* Detail through Subtract 1 and Minimum 14, and the Fac rescaling a linked Detail needs.
 */
void linked_detail(Tree &t, int i, int64_t type, const Link detail, int detail_link)
{
  const int min = add_math(t, i, "minimum", -320.0f);
  const int sub1 = add_math(t, i, "subtract", -360.0f);
  set_float(t.nodes[min].inputs[1], 14.0f);
  set_float(t.nodes[sub1].inputs[1], 1.0f);
  remove_link(t, detail_link);
  add_link(t, detail.from_node, sv(detail.from_socket), sub1, in_id(t, sub1, 0));
  link_out(t, sub1, min, in_id(t, min, 0));
  link_out(t, min, i, "Detail");

  if (type == RIDGED || type == HETERO) {
    const int greater = add_math(t, i, "greater_than", -400.0f);
    set_float(t.nodes[greater].inputs[1], 1.0f);
    add_link(t, detail.from_node, sv(detail.from_socket), greater, in_id(t, greater, 0));
    link_out(t, greater, sub1, in_id(t, sub1, 1));
    return;
  }
  const int clamp = add_helper(t, i, "ShaderNodeClamp", 40.0f);
  set_setting(t.nodes[clamp], "clamp_type", Value::str("minmax"));
  const int mul = add_math(t, i, "multiply", 80.0f);
  set_float(*input(t.nodes[clamp], "Min"), 0.0f);
  set_float(*input(t.nodes[clamp], "Max"), 1.0f);
  if (type == MULTIFRACTAL) {
    const int sub2 = add_math(t, i, "subtract", 120.0f);
    set_setting(t.nodes[sub2], "use_clamp", Value::boolean(true));
    const int add = add_math(t, i, "add", 160.0f);
    set_float(t.nodes[sub2].inputs[0], 1.0f);
    move_fac_links(t, i, add);
    link_out(t, mul, add, in_id(t, add, 0));
    add_link(t, detail.from_node, sv(detail.from_socket), sub2, in_id(t, sub2, 1));
    link_out(t, sub2, add, in_id(t, add, 1));
  } else {
    move_fac_links(t, i, mul);
  }
  add_link(t, i, "Fac", mul, in_id(t, mul, 0));
  add_link(t, detail.from_node, sv(detail.from_socket), clamp, "Value");
  link_out(t, clamp, mul, in_id(t, mul, 1));
}

/* An unlinked Detail below 1 becomes 0, with Fac scaled (and offset) by the old value. */
void low_detail(Tree &t, int i, int64_t type, float *detail)
{
  if (type == RIDGED || type == HETERO) {
    return;
  }
  const float d = *detail;
  const int mul = add_math(t, i, "multiply", 40.0f);
  set_float(t.nodes[mul].inputs[1], d);
  if (type == MULTIFRACTAL) {
    const int add = add_math(t, i, "add", 80.0f);
    set_float(t.nodes[add].inputs[1], 1.0f - d);
    move_fac_links(t, i, add);
    link_out(t, mul, add, in_id(t, add, 0));
  } else {
    move_fac_links(t, i, mul);
  }
  add_link(t, i, "Fac", mul, in_id(t, mul, 0));
  *value_of(t, i, "Detail") = 0.0f;
}

/* Roughness becomes lacunarity ^ -dimension, through Math nodes when either is linked. */
void roughness(Tree &t, int i, float offset, int rough_link, int lac_link)
{
  float *r = value_of(t, i, "Roughness");
  float *lac = value_of(t, i, "Lacunarity");
  if (!r || !lac) {
    return;
  }
  *r = std::fmax(*r, 1e-5f);
  *lac = std::fmax(*lac, 1e-5f);
  const float rough_v = *r, lac_v = *lac;
  const Link rough = rough_link >= 0 ? t.links[rough_link] : Link();
  const Link lacl = lac_link >= 0 ? t.links[lac_link] : Link();

  if (rough_link >= 0) {
    const int max1 = add_math(t, i, "maximum", -400.0f + offset);
    const int mul = add_math(t, i, "multiply", -360.0f + offset);
    const int pow = add_math(t, i, "power", -320.0f + offset);
    set_float(t.nodes[max1].inputs[1], -1e-5f);
    set_float(t.nodes[mul].inputs[1], -1.0f);
    set_float(t.nodes[pow].inputs[0], lac_v);
    remove_link(t, last_link_into(t, i, "Roughness"));
    add_link(t, rough.from_node, sv(rough.from_socket), max1, in_id(t, max1, 0));
    link_out(t, max1, mul, in_id(t, mul, 0));
    link_out(t, mul, pow, in_id(t, pow, 1));
    link_out(t, pow, i, "Roughness");
    if (lac_link >= 0) {
      const int max2 = add_math(t, i, "maximum", -440.0f + offset);
      set_float(t.nodes[max2].inputs[1], -1e-5f);
      remove_link(t, last_link_into(t, i, "Lacunarity"));
      add_link(t, lacl.from_node, sv(lacl.from_socket), max2, in_id(t, max2, 0));
      link_out(t, max2, pow, in_id(t, pow, 0));
      link_out(t, max2, i, "Lacunarity");
    }
  } else if (lac_link >= 0) {
    const int max2 = add_math(t, i, "maximum", -360.0f + offset);
    const int pow = add_math(t, i, "power", -320.0f + offset);
    set_float(t.nodes[max2].inputs[1], -1e-5f);
    set_float(t.nodes[pow].inputs[0], lac_v);
    set_float(t.nodes[pow].inputs[1], -rough_v);
    remove_link(t, lac_link);
    add_link(t, lacl.from_node, sv(lacl.from_socket), max2, in_id(t, max2, 0));
    link_out(t, max2, pow, in_id(t, pow, 0));
    link_out(t, max2, i, "Lacunarity");
    link_out(t, pow, i, "Roughness");
  } else {
    *value_of(t, i, "Roughness") = std::pow(lac_v, -rough_v);
  }
}

void replace_musgrave(Tree &t)
{
  const int count = int(t.nodes.size());
  for (int i = 0; i < count; i++) {
    if (sv(t.nodes[i].idname) != "ShaderNodeTexMusgrave") {
      continue;
    }
    /* Dimension is renamed by name and by identifier, separately. */
    for (Socket &s : t.nodes[i].inputs) {
      if (sv(s.name) == "Dimension") {
        s.name = ustr("Roughness");
      }
    }
    rename_socket(t, i, false, "Dimension", "Roughness", "Roughness");

    Node &n = t.nodes[i];
    const Value *dims = find_setting(n, "noise_dimensions");
    const Value *type_v = find_setting(n, "noise_type");
    const Value dims_copy = dims ? *dims : Value::str("3D");
    int64_t type = MULTIFRACTAL;
    if (type_v && type_v->kind == Value::Kind::String) {
      type = enum_value("ShaderNodeTexNoise", "noise_type", sv(type_v->s));
    } else if (type_v && type_v->kind == Value::Kind::Int) {
      type = type_v->i;
    }
    const Value type_copy = type_v ? *type_v : Value::str("multifractal");
    n.idname = ustr("ShaderNodeTexNoise");
    default_settings(n);
    set_setting(n, "noise_dimensions", dims_copy);
    set_setting(n, "noise_type", type_copy);
    set_setting(n, "normalize", Value::boolean(false));

    const int detail_link = last_link_into(t, i, "Detail");
    const int rough_link = last_link_into(t, i, "Roughness");
    const int lac_link = last_link_into(t, i, "Lacunarity");
    float offset = 0.0f;
    if (detail_link >= 0) {
      offset = (type == RIDGED || type == HETERO) ? -120.0f : -80.0f;
      linked_detail(t, i, type, t.links[detail_link], detail_link);
    } else if (float *detail = value_of(t, i, "Detail")) {
      if (*detail < 1.0f) {
        low_detail(t, i, type, detail);
      } else {
        *detail = std::fmin(*detail - 1.0f, 14.0f);
      }
    }
    /* The links found before may have moved: find them again by their target. */
    roughness(t,
              i,
              offset,
              rough_link >= 0 ? last_link_into(t, i, "Roughness") : -1,
              lac_link >= 0 ? last_link_into(t, i, "Lacunarity") : -1);
  }
}

} // namespace

void rule_distortion(RuleContext &ctx)
{
  if (!before(ctx.f, 282, 4)) {
    return;
  }
  /* Noise and Wave distortion was halved: through a Multiply node when linked. */
  Tree &t = ctx.tree;
  const int count = int(t.nodes.size());
  for (int i = 0; i < count; i++) {
    const std::string_view id = sv(t.nodes[i].idname);
    if (id != "ShaderNodeTexNoise" && id != "ShaderNodeTexWave") {
      continue;
    }
    const int l = link_into(t, i, "Distortion");
    if (l >= 0) {
      const Link old = t.links[l];
      const float x = t.nodes[i].location[0], y = t.nodes[i].location[1] - 240.0f;
      const int mul = add_node(t, "ShaderNodeMath", x, y);
      set_setting(t.nodes[mul], "operation", Value::str("multiply"));
      t.nodes[mul].hide = true;
      set_float(t.nodes[mul].inputs[1], 0.5f);
      remove_link(t, l);
      add_link(t, old.from_node, sv(old.from_socket), mul, in_id(t, mul, 0));
      link_out(t, mul, i, "Distortion");
    } else if (float *d = value_of(t, i, "Distortion")) {
      *d *= 0.5f;
    }
  }
}

void rule_noise_musgrave(RuleContext &ctx)
{
  if (!before(ctx.f, 401, 4)) {
    return;
  }
  update_noise(ctx.tree);
  replace_musgrave(ctx.tree);
}

} // namespace bx::material
