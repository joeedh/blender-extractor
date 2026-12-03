# Milestone 8: objects, collections and armatures

## Goal

- **`blendex export object`:** every object with its type, data, parent, transform,
  computed matrices, material slots, modifiers, constraints, visibility and, for armature
  objects, its pose. The same document lists collections and scenes, so the scene graph
  can be rebuilt from it.
- **`blendex export armature`:** bones (rest pose, in armature space), bone collections
  and bone colors.
- **Same model for every version.** A 2.82 armature exports the bone collections that
  Blender 5.3 creates from its layers and bone groups when it loads the file.
- **Checked against Blender 5.3** by an oracle, as the mesh export is.
- **Also in the query language** (`export(object)`, `export(armature)`) and the TypeScript
  API.

The design below is the version after the pressure test. The last section records what
the first version claimed, and what broke.

## Scope change: the old milestone 8 is split

The implementation plan's milestone 8 listed objects, materials, armatures, MFace,
custom-normal decoding and `MDisps`. That is several milestones of work, and they share
little:

- **Milestone 8 (this plan):** objects, collections, scenes and armatures. Together these
  form the scene graph.
- **Milestone 9: materials.** The corpus's materials use about 50 node types. Blender
  rewrites several of them on load: Principled BSDF sockets in 4.0, MixRGB into Mix in
  3.4, Musgrave into Noise in 4.1, Separate/Combine RGB into Separate/Combine Color. That
  is the largest migration job so far, and it gets its own plan.
- **Milestone 10: mesh extras.** Decoded custom normals, `MDisps`, and MFace-only meshes.
- **Milestone 11:** the old optional milestone 9 (linked libraries, seek tables).

## Facts the design rests on

Checked by reading the corpus with `blendex query` (102 files, versions 2.80 to 5.3),
Blender's source in `C:/dev/blender/main`, and Blender 5.3 itself on 65 corpus files.

### Objects

- **The world matrix is stored only up to 4.1.**
  - Files up to 3.3 have `Object.obmat`. It was renamed `object_to_world` in November
    2022 (3.4/3.5), and moved into the runtime struct in February 2024 (4.2 alpha). The
    4.2, 5.0 and 5.3 corpus files have neither.
  - The stored value is the matrix Blender evaluated when the file was saved, including
    animation, drivers and constraints at the current frame.
- **World composition** is `parent_world × parent_inverse × matrix_basis` for object,
  skeleton and bone parents. With collections and objects un-hidden, this matched
  Blender's `matrix_world` for every object with no animation or constraints in its chain
  (about 2,200 objects in 12 files, 2.80 to 5.3).
- **Bone parents** use the parent bone's stored `pose_mat`:
  - normally `pose_mat` moved along its own Y axis by `Bone.length ×
    parent_bone_head_tail_factor` (that member exists from 5.2; older files mean 1.0);
  - with `BONE_RELATIVE_PARENTING`, `chan_mat` with no offset;
  - `pose_mat` is evaluated data (constraints, drivers, animation included). It is all
    zeros for an armature that was never evaluated (Jeff.blend `MaleRig.001`, 704 bones).
- **Basis matrix:** `T(loc + dloc) · Rδ · R · S(scale ⊙ dscale)`. So a vector is rotated by
  the main rotation first and the delta second.
  - Euler deltas use the object's own rotation mode. `quat` and `dquat` are each
    normalized. Axis-angle deltas use `drotAxis` and `drotAngle`.
  - A zero quaternion counts as a half turn about X. A zero axis gives the identity.
  - No corpus object has a delta, so only synthetic tests check them.
- **Parent types** (`partype & 15`): object 0, skeleton 4, vertex 5, vertex_3 6, bone 7.
  Python calls skeleton "lattice" when the parent is a lattice, else "armature".
- **Rotation modes:** quaternion 0, Euler orders 1 to 6, axis-angle -1.
- **Material slots:** the count is `Object.totcol`, and a slot links to the object exactly
  when `matbits[i]` is set (0 mismatches over 2,255 objects).
- **Visibility:** `restrictflag` bits 1, 2 and 4 are hidden in the viewport, unselectable,
  and hidden in renders.
- **Animation:** `adt` set matches `animation_data` in Python.
- **Modifiers Blender adds when it loads a file:**
  - **300.35:** a `Realize Instances 2.93 Legacy` geometry-nodes modifier (with a new node
    group) after each Nodes modifier that is followed by a modifier of another type. 11
    objects in the dumps.
  - **Before 402.22** (first added at 401.2): an `Auto Smooth` geometry-nodes modifier
    on mesh objects whose mesh has `ME_AUTOSMOOTH`. It is not added when the mesh has
    custom normals, or when the object has a WeightedNormal, NormalEdit or
    Harden-Normals Bevel modifier. With Keep Sharp on a WeightedNormal modifier, it goes
    before the last modifier. 149 objects in 25 files.
  - **403.3:** legacy grease pencil objects become the new type. Blender converts their
    modifiers and adds `Thickness` and per-layer `Tint` and `Thickness` modifiers.
- **Proxies** (9 corpus files, 2.83 to 2.91) are converted into library overrides on load
  (302.1). The result depends on whether the linked library files are on disk: objects
  are deleted and created, and collections change.
- **Library overrides** are rebuilt from their library on load, so their stored state
  (collections, armature layers) is not what Blender shows.

### Armatures

- **Bone layers became bone collections in 4.0** (`versioning_400.cc`, before 400.21,
  and only when the schema lacks `bArmature.collections`). We read Blender's code to
  learn *what* it creates, and reimplement the result:
  - **Layers:** one collection per bit set in `bArmature.layer_used`, named `Layer N`
    (1-based), or `Layer N - <name>` when the armature has a string ID property
    `layer_name_<N-1>`. It is hidden when that bit is clear in `bArmature.layer`. Each
    bone joins the collections of its `Bone.layer` bits.
  - **Bone groups:** for each armature object with a pose, in file order, each
    `bActionGroup` in `pose.agroups` becomes a hidden collection with the group's name,
    even if empty. Each pose channel with `agrp_index` > 0 adds its bone to it.
  - **Order and names:** all layer collections of every armature first, then the group
    collections. A taken name gets `.001`, `.002`, and so on.
  - **Bone colors** (only when `bPoseChannel` has no `color` member): a group's colors
    go to the `Bone` when one object uses the armature, else to each pose channel.
    `customCol` becomes the palette index (-1 is custom).
  - Verified against Blender on 8 armature files.
- **Collection storage from 4.0** is the `collections` ListBase. Blender writes
  `collection_array` as null and rebuilds it from the list on load. From 4.1 the
  hierarchy is in `child_index`, `child_count` and `collection_root_count`; when the root
  count is 0, Blender derives it from the smallest `child_index`.
- **`Bone`:** rest pose in armature space (`arm_head`, `arm_tail`, `arm_mat`, which match
  Python's `head_local`, `tail_local`, `matrix_local` within 2.3e-7). Bone order is
  depth-first, parents first.
- **Inherit scale:** before 2.81, `BONE_NO_SCALE` means `none_legacy`.

### Naming

- Enum values are **Blender's Python identifier, lowercased**: `subsurf`, `child_of`,
  `xyz`, `quaternion`, `axis_angle`, `greasepencil`.
  - The tables (`src/export/enum_names.inc`) are generated from Blender's DNA and RNA by
    `tools/gen_enum_names.py`. The modifier and constraint names match 5.3's exactly.

## Model

The full specification goes in `docs/data-model.md`. Matrices are 4 rows of 4 floats, in
the order `mathutils.Matrix` prints them, so the translation is the last column.

```
Object {
  name, library?
  type                     "mesh", "armature", "empty", "greasepencil", ...
  data: { kind, name: IdRef } | null
  parent: { object: IdRef, type, bone?, vertices? } | null
  parent_inverse           4x4
  rotation_mode            "xyz" ... "zyx", "quaternion", "axis_angle"
  location, rotation_euler, rotation_quaternion, rotation_axis_angle (angle, x, y, z),
  scale, delta_location, delta_rotation_euler, delta_rotation_quaternion, delta_scale
  matrix_basis             4x4, computed from the above
  matrix_world             4x4 | null, computed (see below)
  saved_world              4x4 | null: the stored world matrix (files up to 4.1)
  visibility: { viewport, render, select }
  instance_type            "none" | "collection" | "verts" | "faces"
  instance_collection: IdRef | null
  material_slots: [ { material: IdRef | null, link: "object" | "data" } ]
  modifiers:   [ { name, type, show_viewport, show_render, added_on_load? } ]
  constraints: [ { name, type, enabled, influence } ]
  animated: bool
  pose: [ PoseBone ] | null
  warnings: [ { code, message } ]
}

PoseBone {
  name, rotation_mode, location, rotation_euler, rotation_quaternion,
  rotation_axis_angle, scale, matrix_basis, custom_shape: IdRef | null,
  color: BoneColor, constraints: [ ... ]
}

Collection { name, objects: [IdRef], children: [IdRef], hide_viewport, hide_render,
             instance_offset }
Scene      { name, objects: [IdRef], children: [IdRef] }    its master collection

Armature {
  name
  bones: [ Bone ]
  collections: [ { name, parent: name | null, visible } ]   visible: the own flag
  warnings
}

Bone {
  name, parent: name | null, head, tail, roll, matrix, length,
  use_deform, use_connect, inherit_rotation, inherit_scale, use_local_location,
  use_relative_parent, envelope: { distance, weight, head_radius, tail_radius },
  bbone_segments, collections: [ name ], color: BoneColor
}

BoneColor { palette: "default" | "theme01" ... "theme20" | "custom",
            custom?: { normal, select, active } }

IdRef := "name" | { "name": ..., "library": ... }      a plain string for a local ID
```

- **`matrix_world`** follows the composition above.
  - It is `null` with a warning for vertex parents, curve-path parents (a curve parent
    with `CU_PATH`), parent cycles, and bone parents whose `pose_mat` is all zeros.
  - When anything in the chain is animated or constrained, or has a rigid body, or the
    parent is a bone (stored `pose_mat` is evaluated data), it carries a
    `not_evaluated` warning: Blender may show another value.
- **Modifiers added on load** (Realize Instances, Auto Smooth) are reproduced as entries
  with `added_on_load: true`, from the conditions above. For converted grease pencil
  objects the modifiers are not reproduced; a `grease_pencil_legacy` warning says so.
- **Modifier and constraint settings are not exported.** Each type has its own struct.
  The query language reaches them.
- **Proxies and overrides:**
  - Objects, collections and armatures that are library overrides are not exported, as
    with meshes. They are listed in `linked` with `override_of`, and references to them
    are ordinary IdRefs.
  - A proxy object, and the empty that instanced its proxy group, get a `proxy` warning:
    Blender replaces them with library overrides when it loads the file.

### Document shape

```
blendex export object   FILE [NAME...]   → { file, blender, objects, collections, scenes, linked }
blendex export armature FILE [NAME...]   → { file, blender, armatures, linked }
```

- **Names select objects or armatures** as they select meshes. `collections` and
  `scenes` always list every local collection and scene that is not an override.

## Design

### Sources and adapters

- **`src/export/object/`:**
  - `model.h`, `build.cc` (reads an `Object` through views), `json.cc`.
  - `world.cc`: the parent chain and bone parents, with cycle protection.
  - `scene.cc`: collections and scenes.
  - `rules/added_modifiers.cc`: the Realize Instances and Auto Smooth rules.
- **`src/export/armature/`:**
  - `model.h`, `build.cc`, `json.cc`.
  - `adapt_layers.cc` (no `collections` member): layers and bone groups into
    collections; group colors into bone colors. Needs every armature object in the file,
    so it runs per file, not per armature.
  - `adapt_collections.cc` (4.0+): the ListBase, with the 4.1 hierarchy when present.
  - Inherit scale from `BONE_NO_SCALE` when `inherit_scale_mode` is missing.
- **Shared (`src/export/`):** `document` (header, name lookup, `linked`, IdRef), `fields`
  (member readers), `names` (enum tables), `transform` (rotation and matrix math). These
  exist already; the mesh document uses them.

### Interfaces

- **CLI:** `blendex export KIND FILE [NAME...]` with `KIND` = `mesh`, `object` or
  `armature`. `--buffer` stays mesh-only.
- **Query:** `export(object)` and `export(armature)`.
- **TypeScript:** the binding's `exportMesh` becomes `exportData(out, kind, names,
  maxItems, pretty, buffers)`. `index.ts` gains `exportText(names, {kind})` and
  `exportObjects`/`exportArmatures`. The tests check byte equality with the CLI.

### Errors and robustness

- Every pointer may dangle or point at the wrong struct. Write `null` with a warning
  rather than fail the document.
- Parent chains stop at a repeat (`parent_cycle` warning). Bone trees are walked with an
  explicit stack and a visited set.

## Testing

- **Unit tests** on synthetic files: each rotation mode, deltas, a three-level chain, bone
  parents (plain, relative, head-tail factor, zero `pose_mat`), a parent cycle; layers to
  collections (hidden and unused layers, Bone Manager names, name clashes, a shared
  armature, no pose object); `BONE_NO_SCALE`; the 4.1 hierarchy; the added-modifier rules.
- **Oracle (`tests/oracle/scene/`):**
  - Blender opens the file, un-hides every collection and object and un-excludes every
    layer collection (in memory only), and updates every view layer's depsgraph.
  - `matrix_world` is compared only where blendex has no `not_evaluated` warning and
    Blender evaluated the object.
  - Proxy files (9) and files that crash Blender 5.3 (`DragonPrincess.blend`,
    `FemaleCharTest1.blend`) are skipped, as are override IDs and what Blender creates
    from them.
  - Grease pencil objects' modifiers are not compared.
  - Floats match within 1e-5 relative.
  - Files: the 10 MVP files, and a coverage set of every other armature file plus the
    4.2, 5.0 and 5.3 files and the grease pencil files.
- **Smoke test:** `test_corpus_export` also exports objects and armatures for all 102
  files.

## Order of work

1. Done: `export/document`, `fields`, `names`, `transform`, the mesh document on them,
   and the `ListIter` fix.
2. Objects: model, basis and world matrices, JSON, CLI; then the oracle.
3. Collections and scenes; the added-modifier rules.
4. Armatures: bones, the two collection adapters, colors, inherit scale; then the oracle.
5. Pose bones in the object export.
6. Query, bindings, TypeScript, docs.

## Pressure test (2026-12-02)

A fresh agent got the plan and the code, ran Blender 5.3 on 65 corpus files, and tried to
falsify each claim.

### Survived

- The layers-and-groups conversion to bone collections: names, order, hidden flags,
  `.001` suffixes and members matched Blender on 8 files (except override cases).
- Bone colors move to the bone when one object uses the armature (BaseMesh2: 218 of 218).
- Bone order and rest-pose matrices (10 armatures, within 2.3e-7).
- `obmat` stored up to 3.3; absent from 4.2. World composition for object, skeleton and
  bone parents (about 2,200 static objects).
- Material slots, visibility bits, `animated`, collections and scene master collections.
- The generated modifier and constraint names.

### Broke, and what changed

1. **Bone collections from 4.1 are not in `collection_array`** (written as null). There
   is now one ListBase adapter for 4.0+, with the hierarchy fields when present.
2. **`ListIter` stopped after the first modifier.** Lists whose items start with an
   embedded struct (`ModifierData modifier`) were cut short: 194 of 2,255 objects had
   wrong modifier lists. Fixed in `src/blend/view.cc`, with a regression test and a
   `docs/debugging.md` entry. The corpus has 33 modifier types, not 23.
3. **Blender adds modifiers on load** (Realize Instances, Auto Smooth, grease pencil).
   Added a rules layer and `added_on_load`.
4. **Proxies and overrides** are rebuilt from libraries. They are not exported, or get a
   `proxy` warning; the oracle skips them.
5. **The oracle would have skipped most interesting objects,** because Blender doesn't
   evaluate hidden ones (all 6 bone-parented objects). It now un-hides everything in
   memory.
6. **Delta order** was stated backwards; now `T · Rδ · R · S`.
7. **Bone parents** needed relative parenting (`chan_mat`), the 5.2 head-tail factor, and
   zero `pose_mat` handling.
8. **Names:** `greasepencil`, not `grease_pencil`; `none_legacy` for `BONE_NO_SCALE`.
9. **Missing fields:** instance type and `instance_offset` added; `active_collection`
   dropped (null for all 71 armatures in Blender).

### Not testable on the corpus

Bone Manager layer names, shared armatures in pre-4.0 files, armature objects without a
pose, 4.0 and 4.1 files, deltas, and lattice skeleton parents: synthetic tests only.

## Implementation record (2026-12-02)

- **Done:** `blendex export object|armature`, `export(object)` and `export(armature)` in
  queries, `exportData` in the bindings, and `exportObjects`, `exportArmatures` and
  `exportText(names, {kind})` in TypeScript. The model is documented in
  `docs/data-model-scene.md`.
- **Oracle (`tests/oracle/scene/run.py --all`):** 91 of 91 files match Blender 5.3, with
  8,767 objects, 73 armatures and about 2.47 million compared values.
  - Skipped: 9 files with proxies (Blender rebuilds them from library files), and 2
    files Blender 5.3 crashes on.
  - `matrix_world` is skipped where blendex warns `not_evaluated` (constraints,
    animation, rigid bodies).
- **Found by the oracle, beyond the pressure test:**
  - **Pose order:** Blender rebuilds the pose in bone order on load. Channels are now
    ordered by the bone tree; missing ones get defaults.
  - **`animated`** means an action, drivers or NLA tracks, not just any `AnimData`.
  - **Bone colors** are stored as `char` but meant as unsigned bytes.
  - **Head radius:** files before 405.57 get a connected bone's head radius set to its
    parent's tail radius on load.
  - **`active_collection`** is kept after all. It is null for these 73 armatures, but
    4.0+ files store a name that Blender looks up.
  - **Parent bones** are found by name in the armature, as Blender relinks them, not
    through the channel's stored `bone` pointer.
- **Unit tests:** `tests/test_export_object.cc` covers parent chains, bone parents,
  modifiers, pose order, layer and group conversion with a name clash, unsigned colors
  and the head-radius rule, in both byte orders and pointer sizes.
- **litestl PR #26** (merged; submodule at `c2b75dd`): the TS runtime read the
  binding-info offsets through a stale view when the first allocation grew wasm memory.
  The bigger wasm module hit it.
- **Still untested on real files:** Bone Manager layer names, shared armatures before
  4.0 (whose colors go to pose bones), 4.0 and 4.1 files, lattice parents.
