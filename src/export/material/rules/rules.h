#pragma once

/** \file
 * The changes Blender makes to shader node trees when it loads a file, reimplemented on
 * the model. Each change applies to files older than the version that introduced it.
 *
 * Blender runs them in two passes around the socket sync (sync.h): the first on the
 * sockets as stored, the second on the 5.3 socket layout. `run_before_sync` and
 * `run_after_sync` keep that order.
 */

#include "export/material/model.h"
#include "export/material/settings.h"

namespace bx::material {

struct RuleContext {
  const BlendFile &f;
  const FileFacts &facts;
  Tree &tree;
  /** The material's settings, or nullptr for a node group. */
  StoredSettings *settings;
  util::Vector<Warning, 1> &warnings;
};

void run_before_sync(RuleContext &ctx);
void run_after_sync(RuleContext &ctx);

/* The rules, by area. Each checks its own version gate. */

/** 2.80 to 2.83: changes blendex doesn't make get a warning. (out_of_scope.cc) */
void rule_out_of_scope(RuleContext &ctx);
/** 2.80 and 3.0: subsurface methods Blender no longer has. (principled.cc) */
void rule_principled_subsurface_methods(RuleContext &ctx);
/** 4.0: Principled loses Transmission Roughness; sheen conversion. */
void rule_principled_400_12(RuleContext &ctx);
/** 4.0: coat, subsurface color, emission strength. */
void rule_principled_400_24(RuleContext &ctx);
/** 4.0: specular tint becomes a color; socket renames. */
void rule_principled_400_25(RuleContext &ctx);

/** 3.0: socket identifiers `Name.001` become `Name_001`. (legacy_nodes.cc) */
void rule_socket_id_delimiters(RuleContext &ctx);
/** 3.0: Map Range settings move into storage. */
void rule_map_range_storage(RuleContext &ctx);
/** 3.4: MixRGB becomes Mix. */
void rule_mix_rgb(RuleContext &ctx);
/** 4.0: Glossy becomes Anisotropic; the Sharp distribution becomes GGX. */
void rule_glossy(RuleContext &ctx);
/** 4.0: Velvet becomes Sheen. */
void rule_velvet(RuleContext &ctx);
/** 4.0: Noise textures get `normalize`. */
void rule_noise_normalize(RuleContext &ctx);
/** 2.82: Noise and Wave distortion is halved. (noise.cc) */
void rule_distortion(RuleContext &ctx);
/** 4.1: Noise becomes fBM; Musgrave becomes Noise. (noise.cc) */
void rule_noise_musgrave(RuleContext &ctx);
/** 4.3: reroutes store their socket type; their socket identifiers are fixed. */
void rule_reroute_storage(RuleContext &ctx);
/** 4.4: Mix Shader's second input identifier. */
void rule_mix_shader_identifier(RuleContext &ctx);
/** 5.0: Separate/Combine RGB and HSV become Separate/Combine Color. */
void rule_color_nodes(RuleContext &ctx);
/** 5.0: Normal Map `base`. */
void rule_normal_map_base(RuleContext &ctx);
/** 2.81, after the sync: one-operand Math operations take their link on input 1. */
void rule_math_single_operand(RuleContext &ctx);
/** 4.4, after the sync: Bump's Filter Width. */
void rule_bump_filter_width(RuleContext &ctx);

/** 4.2, after the sync: EEVEE alpha clip and shadow mode None move into the tree.
 * (eevee.cc) */
void rule_eevee_blend_modes(RuleContext &ctx);
/** 4.2: the refraction depth becomes a Value node on Thickness. */
void rule_thickness_value(RuleContext &ctx);
/** 5.0: "Use Nodes" off becomes a frame of new nodes. (use_nodes.cc) */
void rule_remove_use_nodes(RuleContext &ctx);
/** 5.1: output and group I/O nodes can't be muted. */
void rule_unmutable_nodes(RuleContext &ctx);

/** After load, in every file: one active output per output type (the first active one,
 * else the first of the type), and likewise among Group Output nodes. */
void rule_one_active_output(RuleContext &ctx);

/** 4.4: node locations become absolute (from relative to the parent frame). */
void rule_absolute_locations(RuleContext &ctx);

} // namespace bx::material
