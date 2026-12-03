/* EEVEE's 4.2 rewrite ("EEVEE Next"), which moved two material settings into the node
 * tree, in files whose every scene renders with EEVEE:
 *
 * - Alpha clip: the material's alpha source becomes a step at the clip threshold, either
 *   a Greater Than node on the linked alpha or a stepped value.
 * - Shadow mode None: shadow rays see a Transparent BSDF, through a Mix Shader driven by
 *   Light Path's Is Shadow Ray.
 *
 * Both run after the socket sync. Their nodes get legacy locations, which 4.4's
 * conversion to absolute locations has already passed, so they appear at (0, 0).
 * Also here: 4.2's refraction depth as a Value node on the Thickness input. */

#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"
#include "export/material/sync.h"

namespace bx::material {

namespace {

constexpr int MA_BM_CLIP = 3, MA_BM_HASHED = 4, MA_BM_BLEND = 5;
constexpr int MA_BS_NONE = 0, MA_BS_SOLID = 1, MA_BS_CLIP = 2;

bool is(const Node &n, std::string_view idname)
{
  return sv(n.idname) == idname;
}

/* The Material Output EEVEE renders: one for all engines or for EEVEE, preferring the
 * active one. */
int eevee_output(const Tree &t)
{
  int found = -1;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    const Node &n = t.nodes[i];
    if (!is(n, "ShaderNodeOutputMaterial")) {
      continue;
    }
    const Value *target = find_setting(n, "target");
    const bool all = target && target->is("all");
    const bool eevee = target && target->is("eevee");
    if (!all && !eevee) {
      continue;
    }
    if (found < 0) {
      found = i;
      continue;
    }
    const Value *ft = find_setting(t.nodes[found], "target");
    const bool found_all = ft && ft->is("all");
    if (all && !found_all) {
      continue;
    }
    if (is_active_output(n) && !is_active_output(t.nodes[found])) {
      found = i;
    }
  }
  return found;
}

/* What decides a closure's alpha: nothing (opaque), a socket whose value or link is the
 * alpha (or 1 - alpha when `inverted`), full transparency, or more than one blend, which
 * can't be converted. */
struct Alpha {
  enum class State : uint8_t { Opaque, Transparent, Partial, Complex };
  State state = State::Opaque;
  int node = -1;
  util::string socket; ///< input identifier of the deciding socket
  bool inverted = false;

  static Alpha opaque()
  {
    return {};
  }
  static Alpha complex()
  {
    Alpha a;
    a.state = State::Complex;
    return a;
  }
  static Alpha at(State s, int node, std::string_view socket, bool inverted)
  {
    Alpha a;
    a.state = s;
    a.node = node;
    a.socket = ustr(socket);
    a.inverted = inverted;
    return a;
  }
  bool transparent() const
  {
    return state != State::Opaque;
  }
};

float float_of(const Node &n, std::string_view id)
{
  for (const Socket &s : n.inputs) {
    if (sv(s.identifier) == id) {
      return s.value.v[0];
    }
  }
  return 0.0f;
}

const Socket *input_at(const Node &n, int index)
{
  return index < int(n.inputs.size()) ? &n.inputs[index] : nullptr;
}

Alpha alpha_of(const Tree &t, int node, std::string_view socket, int depth);

/* The alpha of the closure arriving at input `socket` of `node`. */
Alpha alpha_into(const Tree &t, int node, std::string_view socket, int depth)
{
  if (depth > 100) {
    return Alpha::complex();
  }
  const int l = link_into(t, node, socket);
  if (l < 0) {
    return Alpha::opaque();
  }
  return alpha_of(t, t.links[l].from_node, {}, depth);
}

/* Combines two closures mixed by `fac` (input of `node`). */
Alpha mixed(const Alpha &a, const Alpha &b, int node, std::string_view fac)
{
  using S = Alpha::State;
  if (a.state == S::Complex || b.state == S::Complex || a.state == S::Partial ||
      b.state == S::Partial)
  {
    return Alpha::complex();
  }
  if (a.state == S::Transparent && b.state == S::Transparent) {
    return Alpha::at(S::Transparent, -1, {}, false);
  }
  if (!a.transparent() && !b.transparent()) {
    return Alpha::opaque();
  }
  return Alpha::at(S::Partial, node, fac, !a.transparent());
}

Alpha added(const Alpha &a, const Alpha &b)
{
  using S = Alpha::State;
  if (a.state == S::Complex || b.state == S::Complex) {
    return Alpha::complex();
  }
  if ((a.state == S::Partial && b.transparent()) ||
      (a.transparent() && b.state == S::Partial))
  {
    return Alpha::complex();
  }
  return a.transparent() ? a : b;
}

/* `alpha_of` for the closure node itself; `socket` is unused. */
Alpha alpha_of(const Tree &t, int node, std::string_view, int depth)
{
  using S = Alpha::State;
  const Node &n = t.nodes[node];
  if (is(n, "NodeReroute")) {
    const Socket *in = input_at(n, 0);
    return in ? alpha_into(t, node, sv(in->identifier), depth + 1) : Alpha::opaque();
  }
  if (is(n, "ShaderNodeGroup")) {
    return Alpha::complex();
  }
  if (is(n, "ShaderNodeBsdfTransparent")) {
    if (link_into(t, node, "Color") < 0) {
      for (const Socket &s : n.inputs) {
        if (sv(s.identifier) == "Color") {
          const float *c = s.value.v;
          if (c[0] == 0 && c[1] == 0 && c[2] == 0) {
            return Alpha::opaque();
          }
          if (c[0] == 1 && c[1] == 1 && c[2] == 1) {
            return Alpha::at(S::Transparent, node, "Color", true);
          }
        }
      }
    }
    return Alpha::at(S::Partial, node, "Color", true);
  }
  if (is(n, "ShaderNodeMixShader")) {
    const Socket *a = input_at(n, 1), *b = input_at(n, 2);
    const Alpha src0 =
        a ? alpha_into(t, node, sv(a->identifier), depth + 1) : Alpha::opaque();
    const Alpha src1 =
        b ? alpha_into(t, node, sv(b->identifier), depth + 1) : Alpha::opaque();
    if (link_into(t, node, "Fac") < 0) {
      const float fac = float_of(n, "Fac");
      if (fac == 0.0f) {
        return src0;
      }
      if (fac == 1.0f) {
        return src1;
      }
    }
    return mixed(src0, src1, node, "Fac");
  }
  if (is(n, "ShaderNodeAddShader")) {
    const Socket *a = input_at(n, 0), *b = input_at(n, 1);
    return added(a ? alpha_into(t, node, sv(a->identifier), depth + 1) : Alpha::opaque(),
                 b ? alpha_into(t, node, sv(b->identifier), depth + 1) : Alpha::opaque());
  }
  const bool principled = is(n, "ShaderNodeBsdfPrincipled");
  if (principled || is(n, "ShaderNodeEeveeSpecular")) {
    const char *id = principled ? "Alpha" : "Transparency";
    const bool inv = !principled;
    if (link_into(t, node, id) < 0) {
      const float v = float_of(n, id);
      if (v == 0.0f) {
        return Alpha::at(S::Transparent, node, id, inv);
      }
      if (v == 1.0f) {
        return Alpha::opaque();
      }
    }
    return Alpha::at(S::Partial, node, id, inv);
  }
  return Alpha::opaque();
}

/* Steps the alpha source at `threshold`. */
void clip_alpha(RuleContext &ctx, float threshold)
{
  Tree &t = ctx.tree;
  const int out = eevee_output(t);
  if (out < 0) {
    return;
  }
  const Alpha alpha = alpha_into(t, out, "Surface", 0);
  if (alpha.state == Alpha::State::Complex) {
    warn(ctx.warnings,
         "not_migrated",
         "Blender could not convert this material's alpha clip (non-trivial alpha "
         "blending)");
    return;
  }
  if (alpha.node < 0) {
    return;
  }
  const int l = link_into(t, alpha.node, sv(alpha.socket));
  if (l >= 0) {
    const Link old = t.links[l];
    remove_link(t, l);
    const int math = add_node(t, "ShaderNodeMath", 0, 0);
    Node &m = t.nodes[math];
    set_setting(m, "operation", Value::str("greater_than"));
    m.hide = true;
    m.parent = t.nodes[alpha.node].parent;
    set_float(m.inputs[1], alpha.inverted ? 1.0f - threshold : threshold);
    add_link(t, old.from_node, sv(old.from_socket), math, sv(m.inputs[0].identifier));
    add_link(
        t, math, sv(t.nodes[math].outputs[0].identifier), alpha.node, sv(alpha.socket));
    return;
  }
  Socket *s = input(t.nodes[alpha.node], sv(alpha.socket));
  if (!s) {
    return;
  }
  if (s->value.kind == SocketValue::Kind::Floats) {
    const float sum = s->value.v[0] + s->value.v[1] + s->value.v[2];
    const float avg = sum >= 3.0f ? 1.0f : sum / 3.0f;
    const float v = float(alpha.inverted ? avg > 1.0f - threshold : avg > threshold);
    const float c[4] = {v, v, v, 1.0f};
    set_floats(*s, c, 4);
  } else {
    const float v = s->value.v[0];
    s->value.v[0] = float(alpha.inverted ? v > 1.0f - threshold : v > threshold);
  }
}

void shadow_none(RuleContext &ctx)
{
  Tree &t = ctx.tree;
  int out = eevee_output(t);
  if (out < 0) {
    return;
  }
  const int old_out = out;
  /* A volume-only material keeps its surface opaque to the camera. */
  if (link_into(t, out, "Surface") < 0 && link_into(t, out, "Volume") >= 0) {
    return;
  }
  if (find_setting(t.nodes[out], "target")->is("all")) {
    /* Split the output so Cycles is unaffected. */
    set_setting(t.nodes[out], "target", Value::str("cycles"));
    const int eevee = add_node(t, "ShaderNodeOutputMaterial", 0, 0);
    set_setting(t.nodes[eevee], "target", Value::str("eevee"));
    t.nodes[eevee].parent = t.nodes[out].parent;
    for (const char *id : {"Volume", "Displacement", "Thickness"}) {
      const int l = link_into(t, out, id);
      if (l >= 0) {
        const Link copy = t.links[l];
        add_link(t, copy.from_node, sv(copy.from_socket), eevee, id);
      }
    }
    out = eevee;
  }
  const int parent = t.nodes[out].parent;
  const int mix = add_node(t, "ShaderNodeMixShader", 0, 0);
  t.nodes[mix].label = ustr("Disable Shadow");
  t.nodes[mix].hide = true;
  t.nodes[mix].parent = parent;
  const int surface = link_into(t, old_out, "Surface");
  if (surface >= 0) {
    const Link copy = t.links[surface];
    add_link(t, copy.from_node, sv(copy.from_socket), mix, "Shader");
    const int existing = link_into(t, out, "Surface");
    remove_link(t, existing);
  }
  add_link(t, mix, "Shader", out, "Surface");

  const int lp = add_node(t, "ShaderNodeLightPath", 0, 0);
  t.nodes[lp].hide = true;
  t.nodes[lp].parent = parent;
  add_link(t, lp, "Is Shadow Ray", mix, "Fac");
  for (Socket &s : t.nodes[lp].outputs) {
    s.hide = sv(s.identifier) != "Is Shadow Ray";
  }

  const int bsdf = add_node(t, "ShaderNodeBsdfTransparent", 0, 0);
  t.nodes[bsdf].hide = true;
  t.nodes[bsdf].parent = parent;
  add_link(t, bsdf, "BSDF", mix, "Shader_001");
}

} // namespace

void rule_eevee_blend_modes(RuleContext &ctx)
{
  StoredSettings *s = ctx.settings;
  if (!s || !before(ctx.f, 402, 51) || !ctx.facts.all_eevee) {
    return;
  }
  const bool has_tree = s->use_nodes && ctx.tree.nodes.size() > 0;
  const bool compatible =
      s->blend_method == MA_BM_HASHED || s->blend_method == MA_BM_BLEND;
  if (has_tree && !compatible && s->blend_shadow != MA_BS_NONE &&
      s->blend_shadow != MA_BS_SOLID)
  {
    if (s->blend_method == MA_BM_CLIP && s->blend_shadow == MA_BS_CLIP) {
      clip_alpha(ctx, s->alpha_threshold);
    } else {
      warn(ctx.warnings,
           "not_migrated",
           "Blender could not convert this material's blend mode (blend and shadow modes "
           "differ)");
    }
  }
  if (has_tree && s->blend_shadow == MA_BS_NONE) {
    shadow_none(ctx);
  }
}

void rule_thickness_value(RuleContext &ctx)
{
  if (!ctx.settings || !ctx.settings->thickness_from_depth) {
    return;
  }
  Tree &t = ctx.tree;
  const int n = int(t.nodes.size());
  for (int i = 0; i < n; i++) {
    if (!is(t.nodes[i], "ShaderNodeOutputMaterial") || !input(t.nodes[i], "Thickness") ||
        any_link_into(t, i, "Thickness") >= 0)
    {
      continue;
    }
    const float x = t.nodes[i].location[0], y = t.nodes[i].location[1] - 160.0f;
    const int v = add_node(t, "ShaderNodeValue", x, y);
    t.nodes[v].parent = t.nodes[i].parent;
    set_float(t.nodes[v].outputs[0], ctx.settings->refraction_depth);
    add_link(t, v, sv(t.nodes[v].outputs[0].identifier), i, "Thickness");
  }
}

} // namespace bx::material
