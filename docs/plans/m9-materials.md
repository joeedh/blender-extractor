# Milestone 9: materials

Status: **done, 2026-12-02.** 100 of 100 corpus files that Blender 5.3 can load match
it (`python tests/oracle/material/run.py --all`). The model is described in
`docs/data-model-material.md`.

## Goal

- **`blendex export material`:** every material with its settings and its shader node
  tree (nodes, sockets with their values, node settings, links), plus the shader node
  groups they use, with each group's interface.
- **Same model for every version.** The output is what Blender 5.3 shows after loading
  the file. A 2.82 Principled BSDF is exported with the 4.0 sockets, and a MixRGB node as a
  Mix node.
- **Checked against Blender 5.3** by an oracle (`tests/oracle/material/`), as for meshes
  and objects.
- **Also in the query language** (`export(material)`) and the TypeScript API
  (`exportMaterials`).

## Facts the design rests on

Checked with `blendex query` over the corpus (102 files, 2.80 to 5.3), Blender's source in
`C:/dev/blender/main` (5.3, file version 503.28), and Blender 5.3 itself on 100 corpus
files. Corrections from the pressure test are folded in and marked "(corrected)".

### The corpus

- 793 materials. About 60 node types; the common ones are Principled BSDF (606),
  Image Texture (319), Math (311), MixRGB (218), Normal Map (141).
- 12 files have shader node groups (56 group nodes). All of them are older than 4.0, so
  only the legacy interface path is checked by the oracle.
- 51 files have a material with `use_nodes == 0`.
- **Old node layouts are rare.** The files older than 2.81 (pipe fox at 280.45 and three
  at 280.53) have 2 Math nodes and no Mapping, Vector Math, Voronoi, Noise or Wave nodes.
  So none of the 2.81 node rewrites fire in the corpus.
- Musgrave: 10 nodes (2.90, 3.0). Glossy: 14 nodes (2.80, 2.82).
- **EEVEE material conversions in 4.2** (corrected) apply to 4 materials: 3 with alpha
  clip and clip shadows, and 1 with shadow mode None. 280.53 had already turned pipe
  fox's shadow-None materials into solid shadows.

### How Blender loads a node tree

- **Pass order:** the "before linking" versioning (BL), then lib-linking, where every
  node's sockets are synced to the 5.3 declaration, then the "after linking" versioning
  (AL), then the tree update.
  - BL blocks run in the order they appear in each `versioning_*.cc`, not by
    subversion (corrected). The rules are run in that order.
- **The socket sync**, per node:
  - Sockets are matched by identifier. A matched socket takes the declaration's name.
  - Same *base* type (corrected: a different subtype, such as Factor vs plain Float,
    counts as the same): the stored value is kept. Different base type: a new socket
    with the declared default replaces it, and its links move to the new socket.
  - A declared socket the file lacks gets the declared default.
  - A stored socket the declaration lacks is deleted with its links.
  - The result is in declaration order.
- **Exceptions to the sync:**
  - Group nodes, Group Input and Group Output take their sockets from the group's
    interface. A group node without a group gets no sockets; one whose group is linked
    from a missing library keeps its stored ones.
  - Script nodes and types with no 5.3 declaration keep their stored sockets.
  - Frames have none.
  - Reroutes (corrected) get their socket identifiers set to `Input`/`Output` (old files
    can have lower case), keeping their links, and storage holding the socket type. The
    type is later recomputed from the links.
- **Nodes inserted by versioning** are named by the type's UI name, made unique in the
  tree (`Math`, `Math.001`, lowest free number), with the type's default width, the
  declaration's socket defaults, and default settings. They are appended to the tree's
  node list; their links are appended to the link list.
- **`socket->link` during loading** (found while implementing): versioning code asks a
  socket's `link` pointer whether it is linked. That pointer is the stored one; removing
  a link clears it, adding one never sets it. A rule that re-links an input therefore
  makes it look unlinked to later rules (`docs/debugging.md`).
- **Members a file's DNA lacks read as zero**, not as DNA defaults.
- **Node locations** are stored relative to the parent frame up to 4.4 (404.12), then
  absolute. Absolute (corrected) = the node's own stored location and its own
  `offsetx/offsety`, plus the sum of its ancestors' stored locations (not their offsets).
  - BL rules before 404.12 place their nodes in the stored (relative) coordinates, which
    404.12 then converts. AL rules write the legacy fields after the conversion, so
    their nodes appear at (0, 0).
- **After load, one active output per output type** (corrected: was missing): the first
  active one stays active; with none, the first of the type becomes active. The same for
  Group Output.
- **Legacy node types still registered in 5.3:** MixRGB (but loading never produces one),
  Separate/Combine XYZ, Vertex Color, Hair Info, Anisotropic (the canonical idname of the
  Glossy BSDF). Not registered: Musgrave, Separate/Combine RGB and HSV, Velvet, Glossy
  (only an alias for Python).
- **Old socket values** (found while implementing): files before 3.0 have their socket
  values read in the 4.4 layout. For a typed vector block that is already converted to
  the 5.3 layout, so its `min`/`max` come out shifted (`docs/debugging.md`).

### What changes on load (in scope)

From a read of Blender's versioning code. Only *what* changes is recorded here; the
implementation is our own. "BL" runs before the socket sync, "AL" after.

| Version | Pass | Change |
|---|---|---|
| 280.52 | BL | Principled with subsurface method 0 → Burley |
| 280.53 | BL | `blend_shadow = solid` when the material has no nodes, no tree, or is opaque |
| 281.2 | BL | Material blend mode Add or Multiply → Blend (the node rewrite that goes with it is out of scope) |
| 281.2 | AL | Math nodes with a one-operand operation: a link into input 2 moves to input 1 when input 1 is unlinked |
| 281.7, 281.10, 281.11 | BL | Noise, Musgrave and Voronoi: dimensions 3D |
| 282.2 | — | Curve mapping extend from the per-curve flag (in the reader) |
| 282.4 | BL | Noise and Wave distortion halved; through a Multiply node when linked |
| 300.25 | BL | Subsurface method other than Burley or Random Walk Skin → Random Walk (Legacy) |
| 300.43 | BL | Socket identifiers `Name.001` → `Name_001` |
| 301.6 | BL | Map Range gets storage: `clamp`, `interpolation_type` from custom1/2, data type float |
| 304.1 | BL | MixRGB → Mix: renamed sockets, `data_type = rgba`, `clamp_result` from the clamp flag, `clamp_factor = true`, `factor_mode = uniform` |
| 400.6 | BL | Glossy → Anisotropic; Sharp distribution → GGX with roughness 0 and its link removed (Glossy, Glass, Refraction) |
| 400.12 | BL | Principled loses Transmission Roughness; Velvet → Sheen BSDF; sheen value and tint conversion |
| 400.16 | BL | Noise: `normalize = true` |
| 400.20 | BL | Group interfaces from the legacy `inputs`/`outputs` lists: outputs first, subtypes dropped |
| 400.24 | BL | Principled: clearcoat → coat (×0.25, Coat IOR), Subsurface Scale (0.05 when subsurface is unused, else the old Subsurface value), subsurface color mixed into base color (a Mix node only when something is linked), Subsurface = 1, Subsurface Color removed, Emission Strength added |
| 400.25 | BL | Principled: Specular Tint float → color (with Mix nodes when linked), socket renames |
| 401.4 | BL | Noise: type fBM, roughness clamped (a Clamp node when linked); Musgrave → Noise with value conversions and inserted Math nodes |
| 401.5, 401.7, 401.9 | BL | Material: transparent shadow; surface render method from `blend_method == blend` (corrected); displacement method from the Cycles ID property. 401.7 and 401.9 are gated on the member missing from the file's DNA (corrected) |
| 402.24 | BL | Material: thickness mode; translucency → `use_thickness_from_shadow`; refraction → slab thickness, plus a Value node with the refraction depth on unlinked Thickness inputs (corrected: was partial) |
| 402.51 | AL | Files where every local scene's engine is exactly `BLENDER_EEVEE` (none: no conversion): alpha clip with clip shadows becomes a Greater Than on the alpha source; shadow mode None, for any blend mode, gets a Disable Shadow Mix Shader, Light Path and Transparent BSDF, and a separate EEVEE output when the output was for all engines (corrected) |
| 402.64 | BL | Material: transparent shadow and render method re-applied in EEVEE files (corrected: was missing) |
| 403.24 | BL | Reroute storage and socket identifiers (ungated: whenever storage is missing) |
| 404.12 | BL | Node locations become absolute |
| 404.16 | BL | Mix Shader second input `Shader.001` → `Shader_001` |
| 404.27 | AL | Bump: Filter Width = 1 |
| 500.14 | BL | Separate/Combine RGB and HSV → Separate/Combine Color with a mode |
| 500.56 | BL | Normal Map: `base = displaced` |
| 500.81 | BL | `use_nodes` removed: a frame, an active EEVEE output with a Principled BSDF, an inactive Cycles output with a Diffuse BSDF; the old active output is deactivated; grease-pencil materials and materials without a tree included |
| 500.107 | BL | Material: the light-probe double-sided flag inverts |
| 501.4 | BL | Output and group I/O nodes can't be muted (corrected: was missing) |
| any | after | One active output per output type |

### Out of scope, with a warning

None of these occurs in the corpus. Where one would apply, the export keeps the stored
data and adds a `not_migrated` warning naming the change (`rules/out_of_scope.cc`):

- before 280.5: trees from before 2.80 (displacement node insertion, roughness squaring);
- 281.2: Add and Multiply blend modes rebuilt with shader nodes;
- 281.3: Vector Math operations (also the 281.3 BL enum remap);
- 281.8: Mapping nodes;
- 281.11: Voronoi Crackle, coloring and Euclidean squaring;
- 283.4: Wave directions (needs Wave settings, which blendex doesn't read yet);
- 402.51: blend and shadow modes Blender itself can't convert (it warns too).

Also not modelled, without a warning: 400.17 Principled Hair model (no corpus node),
forward-compatibility versioning, and group-node sockets taken from the group's
interface (stored sockets are kept; a `linked_group` warning marks the linked case).

## Normalized model

The full description is in `docs/data-model-material.md`.

```json
{"file", "blender", "materials": [Material], "node_groups": [NodeGroup], "linked": [...]}
```

- **Material:** `{name, grease_pencil, settings, node_tree, warnings}`.
  - `settings` uses the Python names (listed in the data-model page).
  - `blend_method` (corrected) is derived from `surface_render_method`, as 5.3's RNA does;
    the stored value would say `clip` where Blender says `hashed`.
  - `node_tree` is `null` only for a material that uses nodes but has none stored.
- **Tree:** `{nodes, links}`.
- **Node:** `{name, type, label, parent, location_absolute, width, mute, hide, inputs,
  outputs, properties}`.
- **Socket:** `{identifier, name, type, hide}`, plus `default_value` where the socket has
  one, outputs included (corrected: RGB and Value nodes keep their value on the output).
- **Link:** `{from_node, from_socket, to_node, to_socket, muted}`, with socket identifiers.
- **NodeGroup:** `{name, interface, nodes, links, warnings}`.
- **Which groups:** without names, every local shader node group. With material names,
  the groups those materials use, directly or through other groups.
- **Not in the model:** socket availability (`enabled`), node colors and sizes other than
  width, previews.

## Design (as built)

### Data, generated from Blender 5.3

- `tools/gen_shader_nodes.py`, run inside Blender 5.3, writes
  `src/export/material/node_decls.inc`: every shader node type's sockets (identifier,
  name, type, default), default settings, default name and width, and every enum's
  `(value, word)` pairs. It adds each node to an empty tree, so default names carry no
  `.001` suffix.

### Code (`src/export/material/`)

- `model.h`: Material, Tree, Node, Socket, Link (with `socket_ptr`), InterfaceItem,
  NodeGroup, and the tagged property `Value`.
- `decls.*`: lookups into `node_decls.inc`.
- `read.*`: the tree as stored; socket values decoded by socket type, with ranges.
- `props.*`: the per-type settings table (Python name, where stored, enum), ramps and
  curve mappings.
- `settings.*`: the material's settings and the material-level changes.
- `interface.*`: group interfaces, legacy lists or the 4.0+ panels.
- `sync.*`: the socket sync.
- `edit.*`: adding nodes and links, `link_into` (Blender's view) and `any_link_into`,
  renames, active outputs, warnings.
- `rules/`: `principled.cc`, `legacy_nodes.cc`, `noise.cc`, `eevee.cc`, `use_nodes.cc`,
  `out_of_scope.cc`, and `rules.cc`, which runs them in Blender's order and holds the
  location and active-output rules.
- `build.*`, `json.*`: the documents, as for objects.
- Shared: `export/idprops.*` (ID properties, moved out of the armature exporter),
  `pointer_array_struct` in `export/fields.*`.

### Oracle

- `dump_material.py` writes, from Blender 5.3, every material's settings and tree and
  every shader group, with every RNA property a node type adds.
- `compare.py` compares by node name: type, label, parent, location (within 0.01),
  width, mute, hide, sockets in order, property values for the keys blendex writes,
  links as a multiset. Floats within 1e-5 relative, with float32 slack. It counts
  properties blendex doesn't write; there are none left on the corpus.
- `run.py` runs the 10 MVP files, or `--all`.

## Pressure test (2026-12-02)

A fresh agent was given the plan and the code, not the reasoning, and tried to falsify
each claim against the corpus, Blender's source and Blender 5.3.

### Claims that survived

- The pass order (BL, sync at lib-linking, AL, update).
- Sync: match by identifier, declared name, declared defaults for missing sockets,
  extras deleted with links, declaration order; script nodes and frames as stated.
- Inserted nodes: appended, lowest free `.NNN`, 5.3 default width.
- Members missing from the DNA read as zero.
- The location formula (with the rewording above).
- The 2.81 and 282.4 rewrites never fire in the corpus.
- Enum values equal the stored numbers for every corpus (type, property) pair, after the
  rule-driven ones.
- The legacy-type list and the corpus counts; node and link order kept.

### Claims that broke, and what changed

- **Reroutes:** identifiers are rewritten and the type comes from links. The reroute rule
  now fixes the identifiers.
- **402.51:** the scene test needs exactly `BLENDER_EEVEE` on every local scene; shadow
  None applies for any blend mode and inserts 4 nodes; the corpus count is 3 + 1. The
  rule follows this.
- **Inserted-node locations:** AL inserts land at (0, 0). Recorded above and in
  `eevee.cc`.
- **`blend_method`:** derived in 5.3. Now derived.
- **Output values:** RGB and Value nodes keep theirs on the output. The model writes
  output values.
- **Non-ShaderNode types in shader trees** (Function nodes, closures, repeat zones...):
  not in the generated table. None is in the corpus; such nodes keep their stored
  sockets and get `unknown_node`. Left for later.
- **Group nodes:** the null-group, missing-library and linked cases. Null groups lose
  their sockets; linked groups get a `linked_group` warning.
- **401.7 wording and gates; missing 402.64, 402.24 extras, 400.24 subsurface details,
  501.4, the active-output rule, the 500.81 details; BL code order.** All added or
  corrected in the table above.
- **`pass_index`** was never compared: the dumper skipped it. Now compared.

### Unverified by the corpus

- Nested frames, and 4.4+ files with real trees (location and interface paths for new
  files).
- The "different base type" sync path outside of rules.
- 4.0+ interfaces with panels.

## Results

- **Oracle:** the 10 MVP files and 100 of 100 corpus files match (2 are skipped because
  Blender 5.3 crashes loading them). The scene and mesh oracles still match.
- **Tests:** `test_export_material` (a synthetic 2.80 file in two byte orders and pointer
  sizes: MixRGB → Mix, "Use Nodes" off, a legacy group interface); the TypeScript tests
  compare `export material` with the CLI on the MVP files.
- **Fixes on the way:** `StructView::field` on an invalid view crashed (old Map Range
  nodes); see `docs/debugging.md`.
