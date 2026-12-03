# Milestone 10: mesh extras

Status: done, 2026-12-02. Pressure-tested before implementation (results at the end).

## Goal

Close the three gaps that `export mesh` still reports as `unsupported` or leaves raw:

- **MFace-only meshes** (files written before 2.63): convert them to faces and corners as
  Blender 5.3 does when it loads them.
- **Custom normals:** export the decoded normals (`corner_normals`, float3 per corner),
  next to the raw `custom_normal` layer.
- **Multires displacement** (`MDisps`, `GridPaintMask`): export the grids instead of
  listing them as unsupported.

Plus two fixes found while surveying:

- **Big-endian files show no IDs.** Their two-character ID codes are stored as integers,
  so the bytes read `\0\0OB`, not `OB\0\0`.
- The oracle set grows to cover files older than 2.80.

## Facts the design rests on

Checked with `blendex`, Blender's source in `C:/dev/blender/main` (5.3), and Blender 5.3.

### Test data

- **The corpus** (102 files, 2.80 to 5.3) has no MFace-only mesh.
  - Custom normals (int16x2) in 10 files: `HandModel`, `NormalMapExample`,
    `HeadSKeyViewPointToonTest`, `Jeff`, `MakeHumanTest2`, `MaleShonen2`, `Head2BToon`,
    `NormalMapExampleOSL`, `Female1`, `Female2`. None has float3 custom normals.
  - MDisps in 25 files, most with a GridPaintMask. No corpus mesh has a `hidden` bitmap,
    external MDisps or mixed `totdisp`: those paths are covered by synthetic tests only.
  - One mesh uses Simple multires before 2.92.1: `MultiresBugTests.blend` (2.91.8).
- **Blender's own test files** (`C:/dev/blender/main/tests/files`) hold 424 files older
  than 2.80; 31 of them are big-endian. They are read in place, like the corpus.
  - The oracle subset is the 139 pre-2.80 files outside `render/` (2.55 to 2.79); 30 of
    those are big-endian. Blender 5.3 refuses big-endian files ("support for these files
    has been removed in Blender 5.0"), so the oracle cannot check them.
  - Before this milestone the mesh oracle matched 76 of the 109 little-endian ones (every
    2.63 to 2.79 file). Every other failure is an MFace-only mesh: about 40 files from 2.55
    to 2.61, such as `animation/dolphin.blend`, `physics/clothtest.blend` and
    `sculpting/sculpt.blend` (which also has face-domain MDisps).
  - No little-endian file is older than 2.55, so the pre-2.50 rules below are covered by
    synthetic tests only.

### MFace conversion in Blender 5.3

- **When:** in the after-linking versioning of 2.80, for files before 281.2, on every mesh
  with `totface > 0` and `totpoly == 0`. All ordinary versioning has already run by then,
  including the 5.x move of attributes into `attribute_storage`.
- **What is created**, per MFace `i` (in order):
  - face `i` with corners `v1, v2, v3` and `v4` when `v4 != 0` (a triangle otherwise);
  - each corner's edge is the MEdge between the corner's vertex and the next, found by
    vertex pair in either order. The first MEdge with that pair wins. A missing edge
    crashes Blender 5.3, so there is no reference; blendex uses edge 0 and warns
    (`mface_edge`).
  - `material_index` from `mat_nr`, `sharp_face` from `flag & ME_SMOOTH` clear. Both
    layers exist even when every value is 0 or false.
  - Face select and hide flags are not converted, and no `.uv_select*` or pin layers are
    made.
- **Face layers (`fdata`) become corner layers:** `MTFace` → a float2 UV map of the same
  name, `MCol` → a byte color (stored `a, r, g, b`, output `b, g, r, a`: red and blue
  swapped, alpha kept as stored), `MDisps` → corner MDisps (each face grid split into
  per-corner grids), tessellated normals → a non-persistent layer (not exported). Every
  other face layer is dropped. Any corner and face layers the file had are discarded
  first.
- **No active or default UV map or color.** The UV maps move into `attribute_storage`
  before the conversion sets the CustomData active flags, so in 5.3 every converted mesh
  has UV `active` and `render` unset and color `active` and `default` unset.
- **Older versioning that matters for these files:**
  - before 250.7: positions come from the reference shape key (`Key.refkey`), for the
    first `min(totvert, totelem)` vertices;
  - 250.2 to 250.8: the active face MDisps layer is freed (and the multires modifier's
    levels drop by one, which the mesh export does not show);
  - before 265.9: `cd_flag` (bevel weight and crease) is set from the data, unless it is
    already nonzero. Files from 2.63 to 2.65 that have MPoly also need this;
  - before 2.42: meshes keep their data in direct arrays, not CustomData. Out of scope
    (no test file).
- **Name collisions:** when a converted UV map or color has the name of an existing
  attribute, 5.3 removes the old attribute. Only point and edge attributes can remain at
  that stage; blendex does not reproduce this (known gap, no test file has it).

### Corner normals in Blender 5.3

- **`Mesh.corner_normals`** depends on the normals domain, decided in this order:
  - float3 `custom_normal` on points, faces or corners (5.x "free normals"): those,
    gathered to corners;
  - an int16x2 `custom_normal` on corners: always corner fans with the custom normals
    applied, even when every face is sharp;
  - otherwise all faces sharp, or all edges sharp: the face normals;
  - no sharp faces or edges: the vertex normals (each face normal weighted by the
    corner's angle, using `safe_acos_approx`);
  - otherwise corner fans.
- **Corner fans:** around each vertex, the corners of its faces (faces in ascending
  order) are grouped into fans. A fan stops at an edge that is marked sharp, used by a
  sharp face, used by one face or more than two, or between faces with opposite winding.
  - The fan normal is the sum of the face normals, each weighted by the corner's angle,
    normalized. A single-corner fan uses its face normal unchanged.
  - Angles use Blender's `safe_acos_approx` polynomial, not `acos`.
  - The walk order (which corner starts a fan, which edge is the reference) decides the
    decoded custom normal, so it must match Blender's exactly.
- **Decoding a custom normal:** each fan has a space (fan normal, a reference edge
  direction projected into its plane, the orthogonal direction, and two reference angles
  from the fan's edges). The fan's stored int16 pairs are averaged (integer division,
  truncating toward zero), and the pair gives two angles as fractions of the reference
  angles. A zero first component gives the fan normal.
  - **A degenerate space is all zeros**, so its corners get `(0, 0, 0)`. This happens on
    needle-like vertices whenever a `custom_normal` layer exists, even if it holds zeros.
- **Face normals:** Newell's method for every face (not the triangle and quad formulas of
  `face_normal_calc`); a zero normal becomes `(0, 0, 1)`.
- **Auto smooth is not involved.** In 5.3 files before 4.1 with custom normals get no
  "Auto Smooth" modifier and no angle-based sharp edges, so the stored sharp flags alone
  define the fans.

### MDisps

- **Layout:** one `MDisps` per corner, with `totdisp` displacements (float3) in a separate
  block, and a `hidden` bitmap of `totdisp` bits (or null). `totdisp` is `grid_size²`.
  - The size comes from `totdisp`, never from `MDisps.level`: 2.5x has no `level` member
    and 5.3 has `_pad` in its place.
  - `hidden` is uint32 words; bit `i` is `word[i >> 5] & (1 << (i & 31))`.
- **The file's DNA calls `disps` a function pointer** (`(*disps)()`), a known quirk of
  Blender's DNA. The data is a raw block of `totdisp × 12` bytes.
- **`GridPaintMask`:** one per corner, `data` holds `grid_size²` floats, with
  `grid_size = 2^(level - 1) + 1`.
- **Face MDisps (before 2.63):** each face's grid count comes from `totdisp` (Blender's
  `multires_mdisp_corners`), and is split into one grid per corner.
- **Changes on load:**
  - 2.92.1: Simple-subdivision multires is converted to Catmull-Clark by evaluating the
    subdivision surface, once per object. That cannot be reproduced without a subdivision
    library: a `not_migrated` warning when an object with such a modifier uses the mesh.
  - External MDisps (stored in a separate `.btx` file) are not in the `.blend`; a warning.
- **No Python API exposes MDisps**, but `bpy.ops.object.multires_external_save` writes
  them to a `.btx` file: a 112-byte header (20 + 4 + one 88-byte layer record), then for
  each corner its `totdisp × 3` floats. It has no mask and no hidden bitmap. The oracle
  compares against that.

## Design

### Model changes (`docs/data-model.md`)

- **`corner_normals`:** `null`, or float3 per corner, as Blender's `Mesh.corner_normals`.
  - By default only for meshes with custom normals. `--normals` (CLI), `normals: 'all'`
    (TypeScript) and a query option give it for every mesh with faces.
  - The raw `custom_normal` attribute stays as it is.
- **`multires`:** `null`, or
  `{grid_size, displacements: float3[corners × grid_size²], hidden: bool[...] | null,
  mask: {grid_size, data: float[...]} | null}`.
  - Grids are in corner order, each row-major. Corners with a different `totdisp` (or
    none) get zeros, with a `multires_grid` warning.
  - `MDISPS` and `GRID_PAINT_MASK` leave `unsupported`.
- **MFace meshes** export like any other mesh. The `fdata` layers leave `unsupported`.

### Code

- `src/format/blocks.cc`: normalize `\0\0XY` codes to `XY\0\0`.
- `src/export/mesh/adapt_mface.cc` (new): topology, `material_index`, `sharp_face`, UV
  maps, colors and MDisps from `MFace` and `fdata`. Runs after the legacy topology when
  it found no MPoly; the MVert/MEdge attributes still come from the legacy adapter.
- `src/export/mesh/rules/`: the 250.2–250.8, 250.7 and 265.9 rules.
- `src/export/mesh/normals.cc` (new): face normals, corner fans, custom normal decoding.
  Runs last, on the final topology and attributes.
- `src/export/mesh/adapt_multires.cc` (new): MDisps and GridPaintMask grids, and the
  2.92.1 warning.
- CLI, query and TypeScript options for `--normals`.

### Oracle

- `dump_mesh.py` adds `corner_normals` (float32 bits) for every mesh with faces;
  `compare.py` compares them where blendex wrote them, with a tolerance of 1e-5 per
  component (blendex follows Blender's float32 operation order, so the measured worst case
  is about 3e-8).
- `run.py --normals` runs blendex with `--normals`, which checks the fan algorithm on
  every mesh of the corpus, not only the custom-normal ones.
- `tests/oracle/multires/` opens each file, runs `multires_external_save` for each object
  with a multires modifier, and compares the `.btx` floats with blendex's
  `displacements`, as float32 bits. Meshes with the `not_migrated` warning are expected to
  differ and are reported without failing.
- The old-file list (`tests/oracle/old_files.txt`) names the little-endian pre-2.80 test
  files, by path relative to `C:/dev/blender/main/tests/files`.

### Tests

- Synthetic (blend_builder, `tests/test_export_mesh_extras.cc`): an MFace mesh (triangle
  and quad, MTFace, MCol, mat_nr, smooth flag, face MDisps, crease with `cd_flag` 0) and a
  corner-MDisps mesh with a hidden bitmap and a mask, in both byte orders, with big-endian
  `\0\0ME` codes; the 250.7 reference-key positions; a flat quad with hand-worked custom
  normals.

## Pressure test

A fresh subagent was given the plan and the code and asked to falsify the plan's claims,
by reading Blender's source and running experiments in Blender 5.3.

**Broke, and the plan changed:**

- **Active UV maps and colors after the MFace conversion.** The plan took them from the
  `fdata` active indices; 5.3 leaves them all unset (7 files). The mesh oracle showed the
  same.
- **Normals domain order.** The plan put "all faces sharp" before custom normals; a
  corner int16x2 `custom_normal` always gives corner fans (checked with an all-flat mesh
  with custom normals in 5.3). The code already did this.
- **Degenerate fan space.** The plan said it gives the fan normal; 5.3 gives `(0, 0, 0)`
  (checked with a needle pyramid). The code already did this.
- **Face normals.** The plan said triangles and quads use cross products; the normals
  code uses Newell for every face. The code already did this.
- **The 2.50 MDisps rule.** "Exactly 250 with subversion over 1" is really 250.2 to 250.8
  (it sits inside the `< 250.9` block). Fixed in `rules::face_mdisps_dropped`.
- **Counts.** 10 corpus files have custom normals, not 8; 424 test files predate 2.80
  (the 139 are the subset outside `render/`); MFace-only files run from 2.55 to 2.61.

**Survived:** the MFace corners, edge lookup, `material_index` and `sharp_face` (rebuilt
from raw data and compared with the oracle for 7 files), MCol channel order, face MDisps
splitting (`sculpt.blend`'s `.btx` equals its face data), the 250.7 and 265.9 rules (by
reading the code), `Mesh.corner_normals` in the Python API, the fan rules and
`safe_acos_approx`, integer averaging, the absence of auto smooth, the MDisps layout and
the `.btx` format, the 2.92.1 conversion (live case: `MultiresBugTests.blend`), and the
big-endian code fix.

**Raised, and how they were handled:**

- An MFace edge missing from MEdge crashes 5.3: blendex uses edge 0 with a warning.
- The reviewer's own float64 reimplementation was off by up to 2e-4, so it suggested a
  tolerance of 2e-4. blendex follows Blender's float32 order and stays within about 3e-8,
  so the tolerance stays at 1e-5.
- Name collisions between converted layers and existing attributes: recorded above as a
  known gap.
