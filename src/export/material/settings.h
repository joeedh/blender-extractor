#pragma once

/** \file
 * A material's own settings (`diffuse_color`, `blend_method`, `use_backface_culling`...),
 * with the changes Blender makes to them on load.
 */

#include "export/material/model.h"

namespace bx::material {

/** What the load-time rules need to know about the file as a whole. */
struct FileFacts {
  /** Every local scene renders with EEVEE (`BLENDER_EEVEE`), and there is one. */
  bool all_eevee = false;
  /** The same, also counting `BLENDER_EEVEE_NEXT`, as Blender 4.1 checks it. */
  bool all_eevee_or_next = false;
};

FileFacts file_facts(const BlendFile &f);

/** The settings as stored, still to be changed by the load rules. */
struct StoredSettings {
  float diffuse[4] = {0.8f, 0.8f, 0.8f, 1};
  float specular[3] = {1, 1, 1};
  float metallic = 0, roughness = 0.4f, spec = 0.5f;
  int blend_method = 0, blend_shadow = 1, surface_render_method = 0;
  int displacement_method = 0, thickness_mode = 0, volume_intersection_method = 0;
  int blend_flag = 0;
  float alpha_threshold = 0.5f, refraction_depth = 0, max_vertex_displacement = 0;
  int pass_index = 0, line_priority = 0;
  float line_color[4] = {0, 0, 0, 0};
  bool use_nodes = true;
  /** 4.2: the refraction depth becomes a Value node on the outputs' Thickness. */
  bool thickness_from_depth = false;
  /** 2.81: the Add or Multiply blend mode became Blend, with shader nodes (not made). */
  bool legacy_blend_mode = false;
};

/** Reads the stored settings of material `ma` and applies the material-level changes
 * Blender makes before the node trees are synced (4.1, 4.2, 5.0). `has_tree` says
 * whether the material has a node tree. */
StoredSettings read_settings_stored(const BlendFile &f,
                                    const StructView &ma,
                                    const FileFacts &facts,
                                    bool has_tree);

/** Writes the final settings into `out.settings`, by Python name. */
void finish_settings(const StoredSettings &s, Material &out);

} // namespace bx::material
