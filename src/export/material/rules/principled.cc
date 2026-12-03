/* The Principled BSDF's changes on load: subsurface methods (2.80, 3.0) and the 4.0
 * rewrite of its inputs (sheen, coat, subsurface, emission, specular tint, renames). */

#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"
#include "export/material/sync.h"

namespace bx::material {

namespace {

constexpr const char *PRINCIPLED = "ShaderNodeBsdfPrincipled";

bool is_principled(const Node &n)
{
  return sv(n.idname) == PRINCIPLED;
}

float float_value(const Socket *s)
{
  return s && s->value.kind == SocketValue::Kind::Float ? s->value.v[0] : 0.0f;
}

/* A color socket's value; (0, 0, 0, 1) when it has none. */
void color_value(const Socket *s, float out[4])
{
  const bool ok = s && s->value.kind == SocketValue::Kind::Floats;
  for (int i = 0; i < 4; i++) {
    out[i] = ok && i < s->value.n ? s->value.v[i] : (i == 3 ? 1.0f : 0.0f);
  }
}

void set_color(Socket &s, const float v[4])
{
  s.idname = ustr("NodeSocketColor");
  set_floats(s, v, 4);
}

/* Adds a float input to a stored node, as Blender's versioning does before the sync. */
Socket &add_float_input(Node &n, const char *identifier, const char *idname, float v)
{
  Socket s;
  s.identifier = ustr(identifier);
  s.name = ustr(identifier);
  s.idname = ustr(idname);
  set_float(s, v);
  n.inputs.append(s);
  return n.inputs.last();
}

void lerp4(float out[4], const float a[4], const float b[4], float t)
{
  for (int i = 0; i < 4; i++) {
    out[i] = a[i] + (b[i] - a[i]) * t;
  }
}

/* A Mix node in color mode, placed relative to node `near` (in stored coordinates). */
int add_color_mix(Tree &t, int near, float dx, float dy)
{
  const float x = t.nodes[near].location[0] + dx, y = t.nodes[near].location[1] + dy;
  const int mix = add_node(t, "ShaderNodeMix", x, y);
  set_setting(t.nodes[mix], "data_type", Value::str("rgba"));
  return mix;
}

void sheen(Tree &t)
{
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (!is_principled(n) || input(n, "Sheen Roughness")) {
      continue;
    }
    /* Links into Sheen Tint are dropped: the tint means something else now. */
    for (int l = any_link_into(t, i, "Sheen Tint"); l >= 0;
         l = any_link_into(t, i, "Sheen Tint"))
    {
      remove_link(t, l);
    }
    Socket *tint = input(n, "Sheen Tint");
    if (!tint) {
      continue;
    }
    Socket *sheen = input(n, "Sheen");
    const float white[4] = {1, 1, 1, 1}, grey[4] = {0.2f, 0.2f, 0.2f, 1};
    if (sheen && link_into(t, i, "Sheen") < 0) {
      sheen->value.v[0] *= 0.2f;
      set_color(*tint, white);
    } else {
      set_color(*tint, grey);
    }
  }
}

void coat(Tree &t)
{
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (!is_principled(n) || input(n, "Coat IOR")) {
      continue;
    }
    const bool linked = link_into(t, i, "Clearcoat") >= 0;
    add_float_input(n, "Coat IOR", "NodeSocketFloat", linked ? 1.2f : 1.5f);
    if (Socket *c = input(n, "Clearcoat")) {
      c->value.v[0] *= 0.25f;
    }
  }
}

void subsurface(Tree &t)
{
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (!is_principled(t.nodes[i]) || input(t.nodes[i], "Subsurface Scale")) {
      continue;
    }
    const float sss = float_value(input(t.nodes[i], "Subsurface"));
    const int sss_link = link_into(t, i, "Subsurface");
    add_float_input(t.nodes[i],
                    "Subsurface Scale",
                    "NodeSocketFloatDistance",
                    sss_link < 0 && sss == 0.0f ? 0.05f : sss);
    if (sss_link < 0 && sss == 0.0f) {
      continue;
    }
    float base[4], sss_color[4];
    color_value(input(t.nodes[i], "Base Color"), base);
    color_value(input(t.nodes[i], "Subsurface Color"), sss_color);
    const int base_link = link_into(t, i, "Base Color");
    const int color_link = link_into(t, i, "Subsurface Color");
    if (sss_link >= 0 || color_link >= 0 || base_link >= 0) {
      const int mix = add_color_mix(t, i, -170, -120);
      Node &m = t.nodes[mix];
      set_floats(*input(m, "A_Color"), base, 4);
      set_floats(*input(m, "B_Color"), sss_color, 4);
      set_float(*input(m, "Factor_Float"), sss);
      /* Copies, since adding links may move the vector. */
      const Link base_l = base_link >= 0 ? t.links[base_link] : Link();
      const Link color_l = color_link >= 0 ? t.links[color_link] : Link();
      const Link sss_l = sss_link >= 0 ? t.links[sss_link] : Link();
      if (base_link >= 0) {
        add_link(t, base_l.from_node, sv(base_l.from_socket), mix, "A_Color");
        remove_link(t, link_into(t, i, "Base Color"));
      }
      if (color_link >= 0) {
        add_link(t, color_l.from_node, sv(color_l.from_socket), mix, "B_Color");
        remove_link(t, link_into(t, i, "Subsurface Color"));
      }
      if (sss_link >= 0) {
        add_link(t, sss_l.from_node, sv(sss_l.from_socket), mix, "Factor_Float");
        add_link(t, sss_l.from_node, sv(sss_l.from_socket), i, "Subsurface Scale");
        remove_link(t, link_into(t, i, "Subsurface"));
      }
      add_link(t, mix, "Result_Color", i, "Base Color");
    }
    Node &n = t.nodes[i];
    float mixed[4];
    lerp4(mixed, base, sss_color, sss);
    if (Socket *b = input(n, "Base Color")) {
      set_floats(*b, mixed, 4);
    }
    if (Socket *s = input(n, "Subsurface")) {
      s->value.v[0] = 1.0f;
    }
    /* The Subsurface Color input is removed, with its links. */
    for (int l = any_link_into(t, i, "Subsurface Color"); l >= 0;
         l = any_link_into(t, i, "Subsurface Color"))
    {
      remove_link(t, l);
    }
    for (int s = 0; s < int(n.inputs.size()); s++) {
      if (sv(n.inputs[s].identifier) == "Subsurface Color") {
        n.inputs.remove_at(s);
        break;
      }
    }
  }
}

void emission(Tree &t)
{
  for (Node &n : t.nodes) {
    if (is_principled(n) && input(n, "Emission") && !input(n, "Emission Strength")) {
      add_float_input(n, "Emission Strength", "NodeSocketFloat", 1.0f);
    }
  }
}

void specular_tint(Tree &t)
{
  const float one[4] = {1, 1, 1, 1};
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (!is_principled(t.nodes[i])) {
      continue;
    }
    Socket *tint = input(t.nodes[i], "Specular Tint");
    if (!tint || sv(tint->idname) == "NodeSocketColor") {
      continue;
    }
    const float old_tint = float_value(tint);
    float base[4];
    color_value(input(t.nodes[i], "Base Color"), base);
    const float metallic = float_value(input(t.nodes[i], "Metallic"));
    float metallic_mix[4], new_tint[4];
    lerp4(metallic_mix, base, one, metallic);
    lerp4(new_tint, one, metallic_mix, old_tint);
    set_color(*tint, new_tint);

    const int tint_link = link_into(t, i, "Specular Tint");
    if (tint_link < 0 && old_tint <= 0.0f) {
      continue;
    }
    const int metallic_link = link_into(t, i, "Metallic");
    const int base_link = link_into(t, i, "Base Color");
    /* Where the metallic mix comes from: a new Mix node, Base Color's source, or nothing
     * (a fixed value). */
    int mm_node = -1;
    util::string mm_socket;
    if (metallic_link >= 0 || (base_link >= 0 && metallic > 0.0f)) {
      const Link base_l = base_link >= 0 ? t.links[base_link] : Link();
      const Link metallic_l = metallic_link >= 0 ? t.links[metallic_link] : Link();
      const int mix = add_color_mix(t, i, -270, -120);
      Node &m = t.nodes[mix];
      set_floats(*input(m, "A_Color"), base, 4);
      set_floats(*input(m, "B_Color"), one, 4);
      set_float(*input(m, "Factor_Float"), metallic);
      if (base_link >= 0) {
        add_link(t, base_l.from_node, sv(base_l.from_socket), mix, "A_Color");
      }
      if (metallic_link >= 0) {
        add_link(
            t, metallic_l.from_node, sv(metallic_l.from_socket), mix, "Factor_Float");
      }
      mm_node = mix;
      mm_socket = ustr("Result_Color");
    } else if (base_link >= 0) {
      mm_node = t.links[base_link].from_node;
      mm_socket = t.links[base_link].from_socket;
    }
    if (tint_link >= 0 || (mm_node >= 0 && old_tint > 0.0f)) {
      const int tint_l_index = link_into(t, i, "Specular Tint");
      const Link tint_l = tint_l_index >= 0 ? t.links[tint_l_index] : Link();
      const int mix = add_color_mix(t, i, -170, -120);
      Node &m = t.nodes[mix];
      set_floats(*input(m, "A_Color"), one, 4);
      set_floats(*input(m, "B_Color"), metallic_mix, 4);
      if (mm_node >= 0) {
        add_link(t, mm_node, sv(mm_socket), mix, "B_Color");
      }
      set_float(*input(m, "Factor_Float"), old_tint);
      if (tint_l_index >= 0) {
        add_link(t, tint_l.from_node, sv(tint_l.from_socket), mix, "Factor_Float");
        remove_link(t, link_into(t, i, "Specular Tint"));
      }
      add_link(t, mix, "Result_Color", i, "Specular Tint");
    }
  }
}

/* Renames an input of every Principled node, by name and by identifier separately, as
 * Blender's helper does. */
void rename_input(Tree &t, const char *old_name, const char *new_name)
{
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (!is_principled(n)) {
      continue;
    }
    for (Socket &s : n.inputs) {
      if (sv(s.name) == old_name) {
        s.name = ustr(new_name);
      }
      if (sv(s.identifier) == old_name) {
        rename_socket(t, i, false, old_name, new_name, sv(s.name));
      }
    }
  }
}

} // namespace

void rule_principled_subsurface_methods(RuleContext &ctx)
{
  const bool burley_default = before(ctx.f, 280, 52);
  const bool legacy = before(ctx.f, 300, 25);
  for (Node &n : ctx.tree.nodes) {
    const bool principled = is_principled(n);
    if (!principled && sv(n.idname) != "ShaderNodeSubsurfaceScattering") {
      continue;
    }
    const char *setting = principled ? "subsurface_method" : "falloff";
    Value *v = find_setting(n, setting);
    if (!v) {
      continue;
    }
    if (burley_default && principled && v->kind == Value::Kind::Int && v->i == 0) {
      *v = Value::str("burley");
    }
    if (legacy && !v->is("burley") && !v->is("random_walk_skin")) {
      *v = Value::str("random_walk_legacy");
    }
  }
}

void rule_principled_400_12(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 12)) {
    return;
  }
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (is_principled(t.nodes[i])) {
      remove_links(t, i, false, "Transmission Roughness");
      Node &n = t.nodes[i];
      for (int s = 0; s < int(n.inputs.size()); s++) {
        if (sv(n.inputs[s].identifier) == "Transmission Roughness") {
          n.inputs.remove_at(s);
          break;
        }
      }
    }
  }
  sheen(t);
}

void rule_principled_400_24(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 24)) {
    return;
  }
  coat(ctx.tree);
  rename_input(ctx.tree, "Clearcoat", "Coat");
  rename_input(ctx.tree, "Clearcoat Roughness", "Coat Roughness");
  rename_input(ctx.tree, "Clearcoat Normal", "Coat Normal");
  subsurface(ctx.tree);
  emission(ctx.tree);
}

void rule_principled_400_25(RuleContext &ctx)
{
  if (!before(ctx.f, 400, 25)) {
    return;
  }
  specular_tint(ctx.tree);
  rename_input(ctx.tree, "Emission", "Emission Color");
  rename_input(ctx.tree, "Specular", "Specular IOR Level");
  rename_input(ctx.tree, "Subsurface", "Subsurface Weight");
  rename_input(ctx.tree, "Transmission", "Transmission Weight");
  rename_input(ctx.tree, "Coat", "Coat Weight");
  rename_input(ctx.tree, "Sheen", "Sheen Weight");
}

} // namespace bx::material
