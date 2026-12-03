/* 5.0 removed the material's "Use Nodes" switch. A material that had it off gets a frame
 * of new nodes reproducing the old flat material: an active EEVEE output fed by a
 * Principled BSDF, and a Cycles output fed by a Diffuse BSDF. Materials without a tree
 * (including grease-pencil ones) get a tree for it. Also 5.1's unmutable nodes. */

#include "export/fields.h"
#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"

namespace bx::material {

void rule_remove_use_nodes(RuleContext &ctx)
{
  StoredSettings *s = ctx.settings;
  if (!s || s->use_nodes || !before(ctx.f, 500, 81)) {
    return;
  }
  Tree &t = ctx.tree;
  int old_output = -1;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    if (sv(n.idname) == "ShaderNodeOutputMaterial" && is_active_output(n)) {
      old_output = i;
      set_active_output(n, false);
    }
  }
  float old_x = 0, old_y = 0, old_w = 0, old_h = 0;
  if (old_output >= 0) {
    const Node &o = t.nodes[old_output];
    old_x = o.location[0];
    old_y = o.location[1];
    old_w = o.width;
    old_h = o.stored.valid() ? float(exporter::get_double(o.stored, "height")) : 100.0f;
  }

  const int frame = add_node(t, "NodeFrame", 0, 0);
  t.nodes[frame].label = ustr("Versioning: Use Nodes was removed");
  const float rgba[4] = {s->diffuse[0], s->diffuse[1], s->diffuse[2], s->diffuse[3]};

  const int eevee_out = add_node(t, "ShaderNodeOutputMaterial", 0, 0);
  set_setting(t.nodes[eevee_out], "target", Value::str("eevee"));
  set_active_output(t.nodes[eevee_out], true);
  const int principled = add_node(t, "ShaderNodeBsdfPrincipled", 0, 0);
  add_link(t, principled, "BSDF", eevee_out, "Surface");
  Node &p = t.nodes[principled];
  set_floats(*input(p, "Base Color"), rgba, 4);
  set_float(*input(p, "Roughness"), s->roughness);
  set_float(*input(p, "Metallic"), s->metallic);
  set_float(*input(p, "Specular IOR Level"), s->spec);
  if (old_output >= 0) {
    p.location[0] = old_x + 1.5f * old_w;
    p.location[1] = old_y;
  }
  t.nodes[eevee_out].location[0] = p.location[0] + 2.0f * p.width;
  t.nodes[eevee_out].location[1] = p.location[1];
  p.parent = frame;
  t.nodes[eevee_out].parent = frame;

  const int cycles_out = add_node(t, "ShaderNodeOutputMaterial", 0, 0);
  set_setting(t.nodes[cycles_out], "target", Value::str("cycles"));
  const int diffuse = add_node(t, "ShaderNodeBsdfDiffuse", 0, 0);
  add_link(t, diffuse, "BSDF", cycles_out, "Surface");
  Node &d = t.nodes[diffuse];
  set_floats(*input(d, "Color"), rgba, 4);
  if (old_output >= 0) {
    d.location[0] = old_x + 1.5f * old_w;
    d.location[1] = old_y + 2.0f * old_h;
  }
  t.nodes[cycles_out].location[0] = d.location[0] + 3.0f * d.width;
  t.nodes[cycles_out].location[1] = d.location[1];
  d.parent = frame;
  t.nodes[cycles_out].parent = frame;
}

void rule_unmutable_nodes(RuleContext &ctx)
{
  if (!before(ctx.f, 501, 4)) {
    return;
  }
  for (Node &n : ctx.tree.nodes) {
    const std::string_view id = sv(n.idname);
    static const char *const UNMUTABLE[] = {"NodeClosureInput",
                                            "NodeClosureOutput",
                                            "GeometryNodeRepeatInput",
                                            "GeometryNodeRepeatOutput",
                                            "NodeGroupInput",
                                            "NodeGroupOutput",
                                            "ShaderNodeOutputAOV",
                                            "ShaderNodeOutputLight",
                                            "ShaderNodeOutputLineStyle",
                                            "ShaderNodeOutputMaterial",
                                            "ShaderNodeOutputWorld"};
    for (const char *u : UNMUTABLE) {
      n.mute = n.mute && id != u;
    }
  }
}

} // namespace bx::material
