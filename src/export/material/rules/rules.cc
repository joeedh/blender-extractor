#include "export/material/rules/rules.h"

#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"

namespace bx::material {

void run_before_sync(RuleContext &ctx)
{
  /* In Blender's version order: some rules place nodes relative to stored locations,
   * which 4.4 makes absolute. */
  rule_out_of_scope(ctx);
  rule_principled_subsurface_methods(ctx);
  rule_distortion(ctx);
  rule_socket_id_delimiters(ctx);
  rule_map_range_storage(ctx);
  rule_mix_rgb(ctx);
  rule_glossy(ctx);
  rule_principled_400_12(ctx);
  rule_velvet(ctx);
  rule_noise_normalize(ctx);
  rule_principled_400_24(ctx);
  rule_principled_400_25(ctx);
  rule_noise_musgrave(ctx);
  rule_thickness_value(ctx);
  rule_reroute_storage(ctx);
  rule_absolute_locations(ctx);
  rule_mix_shader_identifier(ctx);
  rule_color_nodes(ctx);
  rule_normal_map_base(ctx);
  rule_remove_use_nodes(ctx);
  rule_unmutable_nodes(ctx);
}

void run_after_sync(RuleContext &ctx)
{
  rule_math_single_operand(ctx);
  rule_eevee_blend_modes(ctx);
  rule_bump_filter_width(ctx);
  rule_one_active_output(ctx);
}

void rule_one_active_output(RuleContext &ctx)
{
  Tree &t = ctx.tree;
  for (int i = 0; i < int(t.nodes.size()); i++) {
    if (!find_setting(t.nodes[i], "is_active_output")) {
      continue;
    }
    /* Keep the first active node of this type; with none, `i` (the first) becomes active.
     */
    int active = 0;
    for (Node &other : t.nodes) {
      if (sv(other.idname) == sv(t.nodes[i].idname) && is_active_output(other)) {
        active++;
        if (active > 1) {
          set_active_output(other, false);
        }
      }
    }
    if (active == 0) {
      set_active_output(t.nodes[i], true);
    }
  }
}

void rule_absolute_locations(RuleContext &ctx)
{
  if (!before(ctx.f, 404, 12)) {
    return;
  }
  Tree &t = ctx.tree;
  /* The stored (parent-relative) locations of every node, summed up the parent chain. */
  util::Vector<float, 16> x, y;
  for (const Node &n : t.nodes) {
    x.append(n.location[0]);
    y.append(n.location[1]);
  }
  for (int i = 0; i < int(t.nodes.size()); i++) {
    Node &n = t.nodes[i];
    float ax = x[i] + n.offset[0], ay = y[i] + n.offset[1];
    int guard = 0;
    for (int p = n.parent; p >= 0 && guard < int(t.nodes.size()); p = t.nodes[p].parent) {
      ax += x[p];
      ay += y[p];
      guard++;
    }
    n.location[0] = ax;
    n.location[1] = ay;
    n.offset[0] = n.offset[1] = 0;
  }
}

} // namespace bx::material
