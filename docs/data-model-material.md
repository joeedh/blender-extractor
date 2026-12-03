# Normalized data model: materials and shader node groups

This continues `data-model.md` (meshes, and the general rules) and
`data-model-scene.md`. As there, the model is what Blender 5.3 shows after it loads the
file, whichever version wrote it. A 2.82 Principled BSDF comes out with the 4.0 sockets,
a MixRGB node as a Mix node, and a Musgrave texture as a Noise texture.

## `blendex export material`

```
blendex export material FILE [NAME...] [--compact] [--linked] [--no-libraries]
```

- **Which materials:** as for meshes. Without names, every material stored in FILE;
  with names, each must be one of those, or the command fails.
- **Which node groups:** without names, every shader node group stored in FILE. With
  names, the groups those materials use, directly or through other groups.
- **In a query:** `| export(material)` writes one Material per value, for example
  `material["Skin"] | export(material)`. Node groups are not included.
- **In TypeScript:** `exportMaterials(names)`, or `exportText(names, {kind: 'material'})`.
- **No buffer mode:** these documents hold no bulk arrays.
- **`--linked`:** also exports the materials and shader node groups Blender would load
  from the file's libraries, each with `"library"`, and adds a `libraries` list
  ([libraries.md](libraries.md)).

```json
{
  "file": "...", "blender": "2.82.7",
  "materials": [ Material, ... ],
  "node_groups": [ NodeGroup, ... ],
  "linked": [ ... ]
}
```

- **`linked`, IdRefs, enum words:** as in `data-model-scene.md`. Enum values are the
  Python API's words, lowercased (`"multiply"`, `"eevee"`); a value Blender 5.3 doesn't
  know is written as its number.
- **Floats** are written at float32 precision.

## Material

| Key | Meaning |
|---|---|
| `name` | the material's name |
| `grease_pencil` | true for a grease-pencil material (one with `gp_style`) |
| `settings` | the material's own settings, below |
| `node_tree` | `{"nodes", "links"}`, or `null` for a material with no tree |
| `warnings` | `[{"code", "message"}]`, below |

- **A tree from nowhere.** Blender 5.0 removed "Use Nodes". A material that had it off
  gets a frame labelled "Versioning: Use Nodes was removed", holding an active EEVEE
  Material Output fed by a Principled BSDF, and a Cycles output fed by a Diffuse BSDF.
  Materials without a stored tree (grease-pencil ones included) get a tree for it, so
  `node_tree` is rarely `null`.

### `settings`

By Python name, as `bpy.types.Material` has them in 5.3:

`diffuse_color`, `specular_color`, `metallic`, `roughness`, `specular_intensity`,
`surface_render_method`, `blend_method`, `alpha_threshold`, `displacement_method`,
`thickness_mode`, `volume_intersection_method`, `use_backface_culling`,
`use_backface_culling_shadow`, `use_backface_culling_lightprobe_volume`,
`use_transparent_shadow`, `use_transparency_overlap`, `use_raytrace_refraction`,
`use_sss_translucency`, `use_thickness_from_shadow`, `refraction_depth`,
`max_vertex_displacement`, `pass_index`, `line_color`, `line_priority`.

- `blend_method` is derived, as in 5.3: `"blend"` for forward rendering, else
  `"hashed"`. The stored blend mode only matters through the 4.1 and 4.2 changes, which
  turned it into `surface_render_method` and, in EEVEE files, into nodes.

## Node tree

`{"nodes": [Node, ...], "links": [Link, ...]}`, in Blender's order. Nodes Blender adds
on load are at the end of `nodes`, and links it adds at the end of `links`.

### Node

| Key | Meaning |
|---|---|
| `name` | unique in the tree |
| `type` | the 5.3 `bl_idname` (`ShaderNodeBsdfPrincipled`) |
| `label` | the custom label, or `""` |
| `parent` | the frame's name, or `null` |
| `location_absolute` | `[x, y]` in the editor, not relative to the parent frame |
| `width` | |
| `mute`, `hide` | muted; collapsed |
| `inputs`, `outputs` | `[Socket, ...]` in the 5.3 declaration's order |
| `properties` | the node type's own settings by Python name |

- **`properties`** hold the settings a node type adds to `bpy.types.Node`:
  `operation`, `blend_type`, `data_type`, `interpolation`, `image` (an IdRef), `target`,
  `is_active_output`... Enums are words.
  - `color_ramp`: `{"color_mode", "interpolation", "hue_interpolation", "elements":
    [{"position", "color"}]}`.
  - `mapping` (curve nodes): `{"use_clip", "clip_min", "clip_max", "extend",
    "black_level", "white_level", "curves": [[{"location", "handle_type"}, ...], ...]}`.
  - A node type blendex has no settings table for exports none, with an `unknown_node`
    warning.
- **Nodes Blender inserts on load** (for example the Mix nodes of the 4.0 Principled
  conversion, or the collapsed Math nodes that replace a Musgrave texture's ranges) are
  named by their type's default name, made unique (`Math.003`), with the declaration's
  defaults.
  - Those inserted after loading has converted locations (the 4.2 EEVEE ones) sit at
    `(0, 0)`, as in Blender.

### Socket

| Key | Meaning |
|---|---|
| `identifier` | the stable name links use (`Shader_001`) |
| `name` | the shown name |
| `type` | the socket's idname, with its subtype (`NodeSocketFloatFactor`) |
| `hide` | hidden in the editor |
| `default_value` | the value when unlinked: a number, boolean, string, or list of numbers; missing for sockets without one (shaders) |

- Outputs carry `default_value` too where Blender keeps one (an RGB or Value node's value
  lives in its output).
- Availability (`enabled`) is not in the model: Blender computes it from the node's
  settings.

### Link

`{"from_node", "from_socket", "to_node", "to_socket", "muted"}`, with node names and
socket identifiers.

## NodeGroup

| Key | Meaning |
|---|---|
| `name` | the group's name |
| `interface` | `[Item, ...]`, depth first |
| `nodes`, `links` | as in a node tree |
| `warnings` | as for materials |

- **Item:** `{"item_type": "socket" or "panel", "name", "parent"}`, where `parent` is
  the enclosing panel's name or `null`. A socket item adds `in_out`, `identifier`,
  `socket_type` (no subtype: `NodeSocketFloat`), `description`, `hide_value`,
  `default_value` where the type has one, and `min_value`/`max_value` for float, integer
  and vector sockets.
- **Files before 4.0** store two socket lists instead of an interface. Blender lists
  their outputs first, then their inputs, and drops the subtype from the socket type.
- **A quirk kept on purpose:** in files before 3.0 that store a vector value as a typed
  block, Blender 5.3 reads the range shifted, so `min_value` is 0 and `max_value` is the
  stored minimum. blendex reports what Blender does.
- **Group nodes** keep the sockets stored on them. Blender gives them the sockets of the
  group's interface; the two agree unless the group changed after the node was last
  updated. A group node without a group has no sockets.

## Warnings

| Code | Meaning |
|---|---|
| `unknown_node` | blendex has no settings table for this node type; `properties` is empty |
| `linked_group` | a group node uses a group from another file; its sockets are as stored, not as that file's group declares them |
| `not_migrated` | a change Blender makes on load that blendex does not make: 2.81's Vector Math, Mapping and Voronoi changes, 2.81's Add and Multiply blend modes, 2.83's Wave directions, trees from before 2.80, and a 4.2 EEVEE blend-mode conversion Blender itself gives up on |

## How the version changes are made

`docs/plans/m9-materials.md` lists every change Blender makes to materials and shader
trees on load, with its version. In short:

- **Before the socket sync** run the changes Blender makes to the sockets as stored:
  Principled (2.80 to 4.0), MixRGB → Mix (3.4), Glossy and Velvet (4.0), Noise and
  Musgrave (4.1), color nodes (5.0), locations becoming absolute (4.4), "Use Nodes" (5.0).
- **The sync** gives every node the 5.3 declaration's sockets: matched by identifier,
  values kept when the base type agrees, missing sockets added with defaults, extra ones
  removed with their links.
- **After the sync** run the 2.81 Math operand fix, the 4.2 EEVEE blend-mode and shadow
  conversions, the 4.4 Bump fix, and the choice of one active output per output type.
- **Checked** against Blender 5.3 by `python tests/oracle/material/run.py` (the 10 MVP
  files) or `--all` (100 corpus files; all match).
