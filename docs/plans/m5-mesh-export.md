# Milestone 5 plan: mesh export

This refines "Layer 6: exporters" and "Normalized mesh model" in `implementation-plan.md`.
The decisions recorded there still hold: source adapters rather than ordered versioning,
rules in `src/export/mesh/rules/`, and duplicate names kept with a `__DUPLICATE_<domain>`
suffix.

## Scope

- **MVP gate:** the oracle matches on every mesh of the 10 oldest corpus files (2.80 and
  2.82, legacy structs).
- **Smoke test:** `export mesh` succeeds on all 102 files.
- **Adapters for 4.x and 5.x storage are written in this milestone.** They are checked
  against the oracle in milestone 6 (the coverage set), along with shape keys, colors and
  face sets.
- Anything not understood goes to `unsupported`, never into a guess and never into an
  error.

## Command and output

- `blendex export mesh FILE [NAME...] [--compact] [--max-items N]`
- Without names it exports every local mesh. A name that doesn't match any local mesh is a
  query error (exit 3).
- Linked meshes are listed under `"linked": [{name, library}]`. They have no data in this
  file.
- **Exports are never elided by default**, because an export is meant to be complete.
  `--max-items N` turns elision on, for a quick look.
- In queries, `| export(mesh)` writes the same model for each mesh value, elided per
  `--max-items` unless `--full`.
- The output is `{"file", "blender", "meshes": [Mesh...], "linked": [...]}`. Bulk arrays use
  the typed envelope from `output-format.md`, with `$t` set to the model type
  (`"float3"`, `"int32"`, `"bool"`, ...).

## Model

- Mesh `{name, counts, topology, attributes, uv_maps, color_attributes, vertex_groups,
  shape_keys, materials, unsupported, warnings}`, as specified in the main plan.
  `docs/data-model.md` will be the full specification.
- **In-memory form:** `export/mesh/model.h`.
  - Attributes own their data in exact-size byte buffers of the model type, little-endian
    in memory, so the wasm API can hand them over as typed arrays later.
  - The JSON writer serializes the model; there is no second path.
- **Attribute types:** bool (uint8 0/1), int8, int32, int32x2, int16x2, float, float2,
  float3, float4, color_float (float4), color_byte (uint8x4), quaternion (float4), float4x4,
  string (not used by meshes; reported as `unsupported` if found).
- **Domains:** point, edge, face, corner.

## Adapters (chosen by schema, in this order; each claims the layers it understands)

1. **Topology**, one of three:
   - **Legacy:** `MVert`, `MEdge`, `MPoly` and `MLoop` layers, found by CD type plus block
     struct.
   - **Generic 4.x:** `.edge_verts` (int32x2 edge), `.corner_vert` and `.corner_edge`
     (int32 corner) CustomData layers, and `Mesh.poly_offset_indices` (raw int32
     [faces + 1]).
   - **5.x:** the same names inside `Mesh.attribute_storage`.
   - If none fits, the mesh gets counts only, a warning, and every layer in `unsupported`.
2. **Legacy structs → attributes** (applies when topology is legacy):

   | Source | Attribute |
   |---|---|
   | `MVert.co` | `position` float3 point |
   | `MVert.flag & 1` | `.select_vert` |
   | `MVert.flag & 16` | `.hide_vert` |
   | `MVert.bweight / 255` | `bevel_weight_vert`, if `cd_flag & 1` |
   | `MEdge.flag & 1` | `.select_edge` |
   | `MEdge.flag & 4` | `uv_seam` |
   | `MEdge.flag & 16` | `.hide_edge` |
   | `MEdge.flag & 512` | `sharp_edge` |
   | `MEdge.crease / 255` | `crease_edge`, if `cd_flag & 4` |
   | `MEdge.bweight / 255` | `bevel_weight_edge`, if `cd_flag & 2` |
   | `MPoly.mat_nr` | `material_index` int32 |
   | `!(MPoly.flag & 1)` | `sharp_face` |
   | `MPoly.flag & 2` | `.select_poly` |
   | `MPoly.flag & 16` | `.hide_poly` |
   | `MLoopUV.uv` | float2 corner attribute, named after the layer |
   | `MLoopUV.flag & 4` | `.pn.<name>` |
   | `MLoopCol` | color_byte corner attribute, named after the layer |

   - The bool attributes and `material_index` are emitted only when at least one element is
     set (the creation-condition rule).
   - The bit values above are 2.80 DNA facts. The rules about which attributes Blender 5.3
     creates come from the oracle, not from Blender's versioning code.
3. **Generic layers** (all versions): `PROP_*`, `PROP_BYTE_COLOR`, `PAINT_MASK` →
   `.sculpt_mask`, `CUSTOMLOOPNORMAL` → `custom_normal` (int16x2 with an `encoding`),
   `SCULPT_FACE_SETS` → `.sculpt_face_set` (with the sign rule), `BWEIGHT`/`CREASE` layers
   (3.x) → `bevel_weight_*`/`crease_*`. Typed through `cd_layer_data`.
4. **5.x `AttributeStorage`:**
   - `Attribute.data_type`: 0 Bool, 1 Int8, 2 Int16_2D, 3 Int32, 4 Int32_2D, 5 Float,
     6 Float2, 7 Float3, 8 Float4x4, 9 ColorByte, 10 ColorFloat, 11 Quaternion, 12 String,
     13 Float4.
   - `Attribute.domain`: 0 point, 1 edge, 2 face, 3 corner.
   - `storage_type`: 0 is an array (`AttributeArray {data, size}`); 1 is a single value
     (`AttributeSingle`), which is broadcast to the domain size.
5. **Deform:**
   - `MDeformVert` (point CustomData, all versions) → CSR weights.
   - Group names come from `Mesh.vertex_group_names` when that member exists and is
     non-empty. Otherwise they come from the longest `Object.defbase` among the objects
     whose `data` is this mesh.
6. **Shape keys:** `Mesh.key` → `Key.block`. Each `KeyBlock` gives `{name, relative_to
   (name), value (curval), slider_min, slider_max, vertex_group, positions (float3 ×
   totelem)}`.
7. **Materials:** `Mesh.mat[0..totcol)` → names or null.
8. **UV and color metadata:**
   - **UV maps:** the names of all UV attributes. `active` and `render` come from the
     MLoopUV layers' `active`/`active_rnd` (legacy), or from `active_uv_map_attribute` /
     `default_uv_map_attribute` (later versions).
   - **Color attributes:** names, plus `active`/`default` from `active_color_attribute` /
     `default_color_attribute`, or from the MLoopCol layer's `active`/`active_rnd` in older
     files.
9. **Everything else** (MDisps, GridPaintMask, skin, face maps, MFace/MTFace with
   `totface > 0`, unknown CD types) goes to `unsupported`, with `{source, type, struct,
   domain, count}`.

## Rules (`src/export/mesh/rules/`, one function each, with tests)

The rules as implemented, after the pressure test below. `docs/data-model.md` states them
for users.

- **Face order:** if `MPoly.loopstart` decreases anywhere, faces are stably sorted by it.
  The offsets are then running sums of the sorted face sizes. Every face attribute
  follows the new order.
- **Face sets before 3.4.1:** emit `abs()`. Hide flags are not touched.
- **UV selection:**
  - Legacy MLoopUV select flags are dropped.
  - For 3.5 to 5.0.104, the active UV map's `.vs.`/`.es.` pair becomes
    `.uv_select_vert`/`.uv_select_edge`, plus a derived `.uv_select_face`. All other
    per-map layers are dropped.
- **`.uv_seam` → `uv_seam`**, made unique with `.001` if the name is taken.
- **A legacy UV map named like another corner layer** gets `.001`.
- **Duplicate attribute names:**
  - The last in (point, edge, face, corner, then layer order) keeps the name.
  - The others become `<name>__DUPLICATE_<domain>`, with `duplicate_of` set and a warning.
- **Vertex group names before 3.0.11** come from the longest `Object.defbase` among the
  objects using the mesh. The last such object wins a tie.
- **Colors before 4.0:** active and default come from layer flags, then layer indices, in
  Blender's search order.
- **Library overrides** are listed under `linked` with `override_of`, not exported.

## Oracle

- `tests/oracle/dump_mesh.py`, run inside Blender 5.3 with `--background --python`, links
  every mesh **and object** of a file. Objects are needed for vertex group names. It writes
  `build/oracle/<file stem>.json` in the same model.
- **Byte colors** are read through `color_srgb` and rounded back to bytes. **Bools** are
  read through `value`.
- `tests/oracle/compare.py` compares our export with the oracle's:
  - counts and topology must be exact;
  - attributes are matched by `(name, domain, type)`, and float32 data is compared bit for
    bit after converting the JSON numbers to float32;
  - an attribute renamed with `__DUPLICATE_` is reported but not compared.
- `tests/oracle/run.py` runs both over a file list (default: the 10 MVP files) and prints a
  per-mesh pass/fail table. It is not part of ctest, because it needs Blender.

## Code layout

- `src/export/mesh/model.h`, `model_json.cc`: the model and its JSON writer.
- `src/export/mesh/build.cc`: the adapter sequence.
- `src/export/mesh/adapt_legacy.cc`, `adapt_generic.cc`, `adapt_storage.cc`,
  `adapt_deform.cc`, `adapt_shape_keys.cc`.
- `src/export/mesh/rules/*.cc`.
- `src/cli/export.cc`, plus `export(mesh)` in `query/functions.cc`.
- Tests:
  - `tests/test_export_mesh.cc` (synthetic: legacy topology, flags, face reordering,
    duplicates);
  - `tests/test_corpus_export.cc` (all files export, and attribute lengths match the
    domain counts).

## Pressure test (2026-12-02)

A fresh subagent tried to falsify this plan against Blender 5.3, independently of the
implementation. The oracle runs over the MVP and coverage files found the same problems.

### Survived

- **Legacy facts:** the flag bits, the creation conditions for bools and
  `material_index`, crease and bevel /255 gated by `cd_flag`, the renamed layers, and the
  dropping of legacy MLoopUV selection.
- **Oracle method:** byte colors through `color_srgb` are exact.
- **Duplicate names:** the precedence holds across domains (9 corpus cases).
- **Data:** vertex groups from `defbase`, shape key fields, the 5.x enums and single-value
  storage, and 4.x `poly_offset_indices`.

### Broke, and how the plan changed

1. **Face sets** never fed `.hide_poly`. The rule is now `abs()` only, gated on 3.4.1.
2. **UV selection** is converted for 3.5–4.x files, not dropped. Added the `.vs.`/`.es.`
   rule.
3. **`.uv_seam`** was missing its 5.0 rename. Added.
4. **Color active/default** before 4.0 has a search order the plan lacked. Added.
5. **UV active/render** for 3.5–4.x comes from `PROP_FLOAT2` layer indices. Added.
6. **Library overrides** (JeffPoses1) store empty layers. Blender rebuilds them from the
   reference, so they are now reported, not exported.
7. **DragonPrincess** crashes Blender 5.3 on open and loads nothing when linked. It was
   dropped from the oracle set, and so was FemaleCharTest1, which has the same layers.
8. **DNA `char`** must be read unsigned (crease 255 is 1.0). Done in `column_int`.
9. **`-0` in JSON** parses as integer 0 in Python. blendex now writes `-0.0`.
10. **Duplicates within a domain:** the later layer wins. The rule was flipped.
11. **Face reorder:** offsets come from sizes, not starts. Fixed.
12. **Vertex group ties:** the last object wins. Fixed.

### Found by the oracle, not the review

- **Float32 denormals:**
  - The data has them, and Blender keeps their bits.
  - Python inside Blender flushes them to zero (denormals-are-zero mode).
  - So the oracle writes float32 bit patterns.
- **Null-data layers:** null-data layers on empty domains (a UV map on a mesh without
  faces) are empty attributes, not unsupported data.
- **Empty legacy layers in 4.x files:** 4.x files can carry empty legacy `MVert` and
  `MEdge` layers next to the named topology layers. The named layers are now tried first.

### Found by the full-corpus oracle run (100 files)

- **84 of 100 files matched on the first full run.**
- **Skin:** Blender converts `MVertSkin` into `skin_modifier_radius`, `_root` and `_loose`
  in every version, because 5.x still writes skin in the old layout. Added (41 meshes).
- **Special layers:** these layer kinds are converted only for the first layer of each
  kind, and only when it has data. The kinds are paint mask, face sets, custom normals,
  crease, bevel and skin.
  - A null-data face set layer gave an attribute that Blender does not have (8 meshes).
  - Generic `PROP_*` layers do keep their empty attributes.
- **NaN UVs** (MaleShonen2): JSON cannot carry NaN payloads, so the compare treats any
  NaN as equal.

### Not adopted (recorded for milestone 6)

- **Shape key extras:** `use_relative`, `mute` and `interpolation`.
- **Face maps:** 4.0 turned them into bool face attributes named after the object's face
  maps. No corpus file has them, so they would go to `unsupported`.
- **User attributes that shadow derived names** (a legacy `sharp_face` or a face-domain
  `position`): source-only scenarios, with no corpus instance.

## Result

- **MVP gate:** all 10 files match Blender 5.3 exactly (278 meshes).
- **Coverage set:** all 10 runnable files match as well (about 1,700 meshes), with shape
  keys, both kinds of color, 4.2 and 5.x storage, and duplicate names.
- **Whole corpus:** all 100 files that Blender 5.3 can load match exactly (6,576 meshes).
  The two it cannot load are DragonPrincess and FemaleCharTest1.
