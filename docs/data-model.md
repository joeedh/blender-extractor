# Normalized data model

`blendex export` turns the data structures of a .blend file into a model that does not
depend on the Blender version that wrote the file. A mesh saved by 2.80 and the same mesh
saved by 5.3 export to the same thing, matching what Blender 5.3 shows when it loads
either file.

This file covers meshes. Objects, collections, scenes and armatures are in
`data-model-scene.md`. The JSON conventions (typed bulk envelopes, elision, `-0.0`) are
those of `output-format.md`.

## `blendex export mesh`

```
blendex export mesh FILE [NAME...] [--max-items N] [--compact] [--buffer PATH] [--normals]
                         [--linked] [--no-libraries]
```

- **Which meshes:** without names, it exports every mesh stored in FILE with its own
  data. Each name must be one of those meshes, otherwise the command fails (exit code 3).
- **No elision by default:** an export is meant to be complete. `--max-items N` cuts each
  bulk array to N values, for a quick look.
- **In a query:** `| export(mesh)` writes the same model for each mesh value, for example
  `object[type == 1].data | export(mesh)`. Here arrays are elided per `--max-items`
  unless `--full` is given. `export(mesh, normals)` is the query's `--normals`.
- **Buffer mode:** with `--buffer PATH`, bulk arrays go to PATH as binary, and the JSON
  refers to them by offset (`output-format.md`, "Buffer mode").
- **`--normals`:** writes `corner_normals` for every mesh with faces, not only for meshes
  with custom normals.
- **`--linked`:** also exports the meshes Blender would load from the file's libraries,
  each from its library file and with `"library"`, and adds a `libraries` list. See
  [libraries.md](libraries.md).

The output looks like this:

```json
{
  "file": "C:/blender/characters/Worm.blend",
  "blender": "2.82.7",
  "meshes": [ Mesh, ... ],
  "linked": [
    {"name": "Body", "library": "//rig.blend"},
    {"name": "Topology.002", "override_of": {"name": "Topology.001", "library": "//Jeff.blend"}}
  ]
}
```

- **`blender`:** the version and subversion that wrote the file.
- **`linked`:** meshes in the file that have no data of their own there.
  - A **linked mesh** lives in another file; export it from that file, or use `--linked`.
  - A **library override** (`override_of`) is rebuilt by Blender from the mesh it overrides
    whenever the file loads, so its stored layers are not its real data.

## Mesh

```
Mesh {
  name, library?
  counts:     { points, edges, faces, corners }
  topology:   { edge_verts, face_offsets, corner_verts, corner_edges }
  attributes: [ Attribute ]
  uv_maps:          { names, active, render }
  color_attributes: { names, active, default }
  vertex_groups:    { names, active, weights }
  shape_keys: { relative, eval_time, keys: [ ShapeKey ] } | null
  multires:   Multires | null
  corner_normals: float3[corners] | null
  materials:  [ name | null ]
  unsupported: [ Unsupported ]
  warnings:    [ { code, message } ]
}
```

### Domains and counts

| Domain | Count | Blender's names |
|---|---|---|
| `point` | `points` | vertices |
| `edge` | `edges` | edges |
| `face` | `faces` | polygons |
| `corner` | `corners` | loops, face corners |

### Topology

- **`edge_verts`** (`int32x2`, one per edge): the two points of each edge.
- **`face_offsets`** (`int32`, faces + 1): face `i` uses corners
  `face_offsets[i] .. face_offsets[i+1] - 1`. The last value is `corners`.
- **`corner_verts`** (`int32`, one per corner): the point at each corner.
- **`corner_edges`** (`int32`, one per corner): the edge from this corner to the next corner
  of its face.

The topology is kept apart from the attribute list, although Blender 4.0 and later store
it as the attributes `.edge_verts`, `.corner_vert` and `.corner_edge`. Those three never
appear in `attributes`.

### Attributes

```
Attribute { name, domain, type, internal?, encoding?, duplicate_of?, data }
```

- **`name`:** unique within the mesh, and spelled as Blender 5.3 spells it.
- **`internal`:** true for names that start with `.`, which Blender hides from users
  (`.select_vert`, `.sculpt_mask`).
- **`data`:** a bulk envelope with one element per element of the domain. Its `$t` is the
  attribute type.
  - The only exception is a UV map whose data is null in the file, which has 0 elements.
    Blender shows such a map with no values.

| Type | Element | JSON element |
|---|---|---|
| `bool` | 1 byte, 0 or 1 | `0` / `1` |
| `int8` | int8 | number |
| `int32` | int32 | number |
| `int32x2` | 2 × int32 | `[a, b]` |
| `int16x2` | 2 × int16 | `[a, b]` |
| `float` | float32 | number |
| `float2`, `float3`, `float4` | 2, 3 or 4 × float32 | array |
| `color_float` | 4 × float32, linear RGBA | array |
| `color_byte` | 4 × uint8, sRGB RGBA | array of 0–255 |
| `quaternion` | 4 × float32, w x y z | array |
| `float4x4` | 16 × float32, column-major | array |

String attributes do not occur on meshes; one would be reported as `unsupported`.

#### Names Blender gives to data that older files stored differently

| Attribute | Domain, type | Older storage |
|---|---|---|
| `position` | point, float3 | `MVert.co` |
| `.select_vert`, `.hide_vert` | point, bool | `MVert.flag` bits 1 and 16 |
| `bevel_weight_vert` | point, float | `MVert.bweight` / 255, when `Mesh.cd_flag & 1` |
| `.select_edge`, `.hide_edge` | edge, bool | `MEdge.flag` bits 1 and 16 |
| `uv_seam` | edge, bool | `MEdge.flag` bit 4; `.uv_seam` in 4.x |
| `sharp_edge` | edge, bool | `MEdge.flag` bit 512 |
| `crease_edge` | edge, float | `MEdge.crease` / 255, when `cd_flag & 4` |
| `bevel_weight_edge` | edge, float | `MEdge.bweight` / 255, when `cd_flag & 2` |
| `material_index` | face, int32 | `MPoly.mat_nr` |
| `sharp_face` | face, bool | `MPoly.flag` bit 1 clear (not smooth) |
| `.select_poly`, `.hide_poly` | face, bool | `MPoly.flag` bits 2 and 16 |
| *UV map name* | corner, float2 | `MLoopUV.uv` |
| `.pn.<uv map>` | corner, bool | `MLoopUV.flag` bit 4 (pinned) |
| `.uv_select_vert`, `.uv_select_edge` | corner, bool | `.vs.<active uv map>`, `.es.<active uv map>` (3.5–4.x) |
| `.uv_select_face` | face, bool | derived; see below |
| `.sculpt_mask` | point, float | the paint mask layer |
| `.sculpt_face_set` | face, int32 | the face set layer |
| `custom_normal` | corner, int16x2 | the custom loop normal layer |
| `crease_vert`, `crease_edge`, `bevel_weight_*` | float | separate crease and bevel layers (3.x) |
| `skin_modifier_radius` | point, float2 | `MVertSkin.radius[0..1]` (all versions) |
| `skin_modifier_root`, `skin_modifier_loose` | point, bool | `MVertSkin.flag` bits 1 and 2 |

#### When Blender creates an attribute

- **Bools and `material_index` from legacy flags** exist only if at least one element is
  set or nonzero.
- **`crease_edge` and the bevel weights from legacy structs** exist whenever their
  `cd_flag` bit is set, even if every value is 0.
- **A pin layer** (`.pn.<map>`) exists only if some corner is pinned.
- **Special layers** (paint mask, face sets, custom normals, crease and bevel layers,
  skin):
  - Only the first layer of each kind is converted, and only if it has data.
  - Skin always gives all three attributes.
- **Generic attribute layers** with no data on an empty domain still exist, with 0
  elements.
- **UV selection:** legacy MLoopUV selection flags are dropped. In 3.5–4.x files, the
  active UV map's `.vs.` and `.es.` layers become `.uv_select_vert` and `.uv_select_edge`,
  but only when both exist. Then `.uv_select_face` is added: a face is selected when every
  one of its corners' `.uv_select_edge` values is set. Every other `.vs.`/`.es.` layer is
  dropped.

#### Face maps (files before 4.0)

Face maps were names on each object, plus an int per face on the mesh (-1 meaning none).
Blender 5.3 turns them into bool face attributes:

- **One bool per value that occurs** (other than -1), true on the faces with that value.
  It starts with the temporary name `.temp_face_map_<value>`.
- **Renaming:** each object whose data is the mesh, in file order, renames
  `.temp_face_map_<i>` after its `i`-th face map. A rename does not happen when:
  - the temporary attribute was already renamed (by an earlier object) or does not exist;
  - the face map name is empty;
  - the name is `position`, `material_index`, `sharp_edge` or a topology name;
  - the name is already an attribute or a vertex group, which includes earlier renames.
  `sharp_face` is allowed, because it is a face bool.
- **Unconverted values keep the temporary name.** Blender shows those names too.
- **The int values themselves are not exported**, because Blender 5.3 hides them.
- **If the mesh already has an attribute or vertex group named `face_maps`**, nothing is
  converted, and the mesh gets a `face_maps` warning.

#### Renames that keep names unique

- **`uv_seam`:** if another attribute or a vertex group already uses the name, the seam
  attribute becomes `uv_seam.001`, `.002` and so on.
- **Legacy UV maps:** a UV map whose name another corner layer uses (for example a
  vertex color layer) becomes `<name>.001`.
- **The same name in two domains:** Blender 5.3 keeps only one of them, the last in the
  order point, edge, face, corner, then layer order. blendex keeps the others too:
  - Each is renamed `<name>__DUPLICATE_<domain>` (`Color__DUPLICATE_point`), with `_2`,
    `_3` and so on if that name is taken.
  - It gets `"duplicate_of": "<name>"`.
  - The mesh's `warnings` gets a `duplicate_attribute_name` entry.
  - A renamed attribute is not listed in `uv_maps` or `color_attributes`.

#### Other conversions

- **Face sets** in files older than 3.4.1 could be negative (meaning hidden). Blender
  5.3 takes the absolute value and does not touch the hide flags.
- **Face order:** legacy faces can be stored out of corner order. They are then sorted by
  their first corner (stably). Every face attribute follows the new order, and the face
  offsets become running sums of the face sizes. The mesh gets a `face_order` warning.
- **Leftover layers in 5.1+ files:** from file version 5.1.19 on, Blender reads
  attributes only from attribute storage. A generic layer still in the old CustomData
  lists (for example the hidden face-map values of a converted file) is ignored, with a
  `stale_layer` warning.
- **Custom normals** (`custom_normal`) are exported as stored, two int16 per corner in
  Blender's corner-space encoding. They carry `"encoding": "loop_space_int16x2"`.

#### Faces stored as MFace (files before 2.63)

Before 2.63 a mesh stored its faces as `MFace` triangles and quads, with UVs, colors and
multires grids per face. Blender 5.3 converts such a mesh when it loads the file, and
blendex exports the result:

- **Faces:** one per MFace, in order, with corners `v1, v2, v3` and `v4` when `v4` is not
  0. Each corner's edge is the stored edge joining its vertex to the next one (the first
  such edge, if there are several). A corner with no such edge gets edge 0 and an
  `mface_edge` warning (Blender 5.3 crashes on these meshes).
- **`material_index`** (from `mat_nr`) and **`sharp_face`** (faces not marked smooth) are
  always present, even when every value is 0 or false.
- **UV maps** (`MTFace`) become float2 corner attributes of the same name, and **colors**
  (`MCol`) byte color corner attributes, with alpha as stored. No UV map is active or
  render, and no color is active or default, as in Blender 5.3.
- **Face multires grids** are split into one grid per corner (see Multires).
- **Dropped:** face select and hide flags, and every other face layer. Corner and face
  layers the file had next to the MFaces are discarded too.

#### Versions before 2.66

- **Before 2.65.9,** crease and bevel weight layers exist only when some element has a
  nonzero value; the file's `cd_flag` is not trusted.
- **Before 2.50.7,** the reference shape key's points replace the vertex positions (shape
  keys were applied to the mesh itself then).
- **2.50.2 to 2.50.8:** face multires grids are dropped.

### UV maps and color attributes

- **`uv_maps.names`:** the visible float2 corner attributes, in order.
- **`active`:** the map shown in the editor. **`render`:** the one used for rendering.
- **`color_attributes.names`:** the visible `color_float` and `color_byte` attributes on
  points and corners.
- **`active`:** the color attribute being edited. **`default`:** the one used for
  rendering.
- **Where they come from:**
  - **5.x files** name them directly.
  - **3.2–4.x files** name the colors.
  - **Older files** use per-layer flags and indices. For colors before 4.0, Blender
    searches in this order:
    1. an explicit active or render flag on a point layer, then on a corner layer;
    2. the active or render index of float colors on points, then byte colors on points;
    3. the same two on corners.
  - **MFace meshes (before 2.63)** have none: no UV map is active or render, and no
    color is active or default.

### Vertex groups

```
vertex_groups {
  names:   [ name ]
  active:  name | null
  weights: { offsets: int32[points + 1], group: int32[], weight: float[] } | null
}
```

- **`weights`:** for point `i`, its weights are entries `offsets[i] .. offsets[i+1] - 1`
  of `group` (an index into `names`) and `weight`, in stored order.
- **Names in files older than 3.0:** these files kept group names on objects. Among the
  objects that use the mesh, the longest list wins, and the last such object wins a tie.
  This is what Blender does when it loads such a file.

### Shape keys

```
shape_keys { relative, eval_time, keys: [ ShapeKey ] } | null
ShapeKey { name, relative_to, value, slider_min, slider_max, frame, mute, interpolation,
           vertex_group, positions }
```

- **`null`** when the mesh has no shape keys at all. A mesh with an empty set of keys has
  `keys: []`.
- **`relative`:** true when keys blend relative to other keys (the usual case). When
  false, the keys are absolute: `eval_time` chooses a point between them by `frame`.
- **`eval_time`:** the evaluation time of absolute keys.
- **Order:** the first key is the basis.
- **`relative_to`:** the name of the key this one is relative to.
- **`frame`:** the key's time for absolute keys. It is the stored `pos` × 100, which is
  what Blender shows.
- **`mute`:** the key is switched off.
- **`interpolation`:** `linear`, `cardinal`, `bspline` or `catmull_rom`, for absolute keys.
- **`positions`:** float3 per point. A key stored with fewer points than the mesh is padded
  with zeros and adds a `shape_key_size` warning.

### Corner normals

- **`corner_normals`:** the normal of each corner, as Blender 5.3's `Mesh.corner_normals`
  gives it. Present for meshes with custom normals, or for every mesh with faces when
  asked for (`--normals`). Otherwise `null`.
- **How Blender picks them** (the mesh's normals domain):
  - float3 custom normals (5.x) are used as they are, gathered to corners;
  - with int16x2 custom normals, each corner's normal is decoded from its smooth fan;
  - otherwise, all faces flat or all edges sharp: the face normals;
  - no flat faces and no sharp edges: the vertex normals (face normals weighted by the
    corner angles);
  - otherwise each smooth fan's normal.
- **Smooth fans** are the corners around a vertex joined by smooth edges: edges that are
  not marked sharp, not used by a flat face, used by exactly two faces, and with both
  faces wound the same way.
- **Zero normals:** a fan with custom normals whose frame cannot be built (a needle-like
  vertex) gets `(0, 0, 0)`, as in Blender.
- **Precision:** within 1e-5 of Blender's per component, and in practice within about
  3e-8.

### Multires

```
Multires {
  grid_size
  displacements: float3[corners × grid_size²]
  hidden: bool[corners × grid_size²] | null
  mask: { grid_size, data: float[corners × grid_size²] } | null
}
```

- **`displacements`:** one grid per corner, in corner order, each row-major. They are the
  stored displacements, relative to the subdivided surface; blendex does not subdivide.
- **`grid_size`:** from the first corner with data. A corner whose grid has another size
  (or none) gets zeros and a `multires_grid` warning.
- **`hidden`:** hidden grid points, or `null` when no corner has any.
- **`mask`:** the sculpt paint mask grids, with their own `grid_size`.
- **Not exported:**
  - grids saved to an external file, with a `multires_external` warning (the layer stays
    in `unsupported`);
  - **files before 2.92.1 with Simple multires:** Blender recomputes these grids for
    Catmull-Clark subdivision on load, which blendex cannot do. It exports them as
    stored, with a `not_migrated` warning.

### Materials

- **`materials`:** the mesh's material slots, as names. An empty slot is `null`.

### Unsupported data

```
Unsupported { source, type, struct?, name?, domain?, count }
```

- **Never dropped silently:** data that blendex does not export is listed here.
  - a second layer of a special kind (two paint masks, say), which Blender ignores
  - layer types the file's Blender version does not explain (`CD_52` from non-mainline
    builds)
  - tessellated face layers (`MFace` and its `fdata` layers) left next to real faces, in
    files from 2.63 to 2.79. Blender ignores them.
- **Empty layers are not listed:** a layer with no data on an empty domain (a UV map on a
  mesh without faces) holds nothing, so it is not reported.

### Warnings

| Code | Meaning |
|---|---|
| `face_order` | legacy faces were sorted into corner order |
| `face_size` | some legacy face sizes do not match their offsets |
| `face_offsets` | `poly_offset_indices` is missing or short |
| `short_layer` | a layer has fewer elements than its domain; the rest are zero |
| `no_topology` | no supported topology storage was found |
| `duplicate_attribute_name` | an attribute was renamed by the duplicate-name rule |
| `deform_layout`, `deform_weights` | vertex weights could not be read |
| `shape_key_size` | a shape key has the wrong number of points |
| `face_maps` | face maps could not be converted, or Blender hides them |
| `stale_layer` | a 5.1+ file has a generic layer outside attribute storage, which Blender ignores |
| `mface_edge` | an MFace corner has no matching edge; it uses edge 0 |
| `multires_grid` | some multires grids have another size; they are zero |
| `multires_data` | some multires displacement data is missing or short |
| `multires_external` | the multires grids are in an external file |
| `not_migrated` | Blender changes this data on load in a way blendex cannot reproduce |
| `bad_count` | an element count is larger than the file could hold, so the file is corrupt; the mesh is exported empty |

## Checking against Blender

`tests/oracle/` checks the exporter against Blender 5.3 itself:

- `dump_mesh.py` links each mesh of a file into Blender and writes what Blender sees, in
  this model.
- `compare.py` compares that with `blendex export mesh`: counts and topology exactly, and
  attributes by name, domain and type, with float32 values compared bit for bit. The one
  exception is NaN: JSON writes NaN as the string `"NaN"`, without its payload, so any NaN
  matches any NaN.
- No corpus file has face maps, so `tests/oracle/face_maps/run.py` checks the face-map
  rules on patched copies of corpus files (`docs/plans/m6-coverage.md`). The copies go to
  `build/oracle/face_maps/`, never into the repo.
- `run.py` runs both over the 10 MVP files, or over the files named on its command line
  or listed in a file passed with `--list`.
  - `--normals` exports `corner_normals` for every mesh, which checks the normals code on
    meshes without custom normals too. They are compared within 1e-5.
  - `--old` adds Blender's own little-endian test files from before 2.80
    (`tests/oracle/old_files.txt`, in `$BLENDER_TESTS`), which cover MFace meshes.
- `tests/oracle/multires/run.py` has Blender save each multires mesh's grids
  (`multires_external_save`) and compares them with `displacements`, bit for bit.

```
python tests/oracle/run.py
python tests/oracle/run.py "Nami Test.blend" Jeff.blend
python tests/oracle/run.py --old --normals
python tests/oracle/multires/run.py
```

Its outputs go to `build/oracle/`, which is never committed, because they are derived
from private files.
