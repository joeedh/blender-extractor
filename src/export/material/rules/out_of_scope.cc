/* Load-time changes from 2.80 and 2.81 to 2.83 that blendex does not make. Each rewires
 * or inserts nodes, and none occurs in the test corpus (its oldest files have no such
 * nodes). Where one would apply, the stored data is exported with a `not_migrated`
 * warning naming the change. The texture `dimensions` resets of 2.81 are simple, so they
 * are made here rather than warned about. */

#include "export/material/edit.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/material/rules/rules.h"

namespace bx::material {

namespace {

bool has_node(const Tree &t, std::string_view idname)
{
  for (const Node &n : t.nodes) {
    if (sv(n.idname) == idname) {
      return true;
    }
  }
  return false;
}

void set_3d(Tree &t, std::string_view idname, const char *setting)
{
  for (Node &n : t.nodes) {
    if (sv(n.idname) == idname) {
      set_setting(n, setting, Value::str("3D"));
    }
  }
}

} // namespace

void rule_out_of_scope(RuleContext &ctx)
{
  const BlendFile &f = ctx.f;
  Tree &t = ctx.tree;
  if (!before(f, 283, 4) || t.nodes.size() == 0) {
    return;
  }
  auto warn_if = [&](bool applies, const char *change) {
    if (applies) {
      warn(ctx.warnings,
           "not_migrated",
           "blendex does not make Blender's change: %s",
           change);
    }
  };
  warn_if(before(f, 280, 5), "node trees from before 2.80 (displacement, roughness)");
  warn_if(ctx.settings && ctx.settings->legacy_blend_mode,
          "2.81 Add and Multiply blend modes rebuilt with shader nodes");
  warn_if(before(f, 281, 3) && has_node(t, "ShaderNodeVectorMath"),
          "2.81 Vector Math operations");
  warn_if(before(f, 281, 8) && has_node(t, "ShaderNodeMapping"),
          "2.81 Mapping node inputs");
  warn_if(before(f, 281, 11) && has_node(t, "ShaderNodeTexVoronoi"),
          "2.81 Voronoi features, coloring and distances");
  warn_if(before(f, 283, 4) && has_node(t, "ShaderNodeTexWave"), "2.83 Wave directions");

  if (before(f, 281, 7)) {
    set_3d(t, "ShaderNodeTexNoise", "noise_dimensions");
  }
  if (before(f, 281, 10)) {
    set_3d(t, "ShaderNodeTexMusgrave", "noise_dimensions");
  }
  if (before(f, 281, 11)) {
    set_3d(t, "ShaderNodeTexVoronoi", "voronoi_dimensions");
  }
}

} // namespace bx::material
