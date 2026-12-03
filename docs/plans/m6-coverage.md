# Milestone 6: coverage

## Where it stands

- **The milestone's gate is already met.** It asked for the oracle to pass on the coverage
  set, meaning shape keys, colors, face sets, 4.x and 5.x. Milestone 5 ended with all 100
  corpus files that Blender 5.3 can load matching exactly (6,576 meshes).
- **What is left** is the mesh data that milestone 5 deferred:
  1. the shape key fields not yet exported;
  2. face maps.
- **MFace-only meshes** (files from before 2.63) stay in milestone 8, as planned. The corpus
  has none.

The sections below are the plan as first written. The pressure test that follows
records what broke and what was built instead.

## 1. Shape key fields

- **New per-key fields:**
  - `mute`: `KeyBlock.flag` bit 0.
  - `interpolation`: `KeyBlock.type`, one of `linear`, `cardinal`, `bspline`,
    `catmull_rom` (0 to 3).
  - `frame`: `KeyBlock.pos`, the key's time for absolute keys.
- **New per-mesh fields:**
  - `relative`: `Key.type == 1`.
  - `eval_time`: `Key.ctime`.
- **Format change:** `shape_keys` becomes `{relative, eval_time, keys: [...]}`, or `null`
  when the mesh has no `Key`.
  - The old array had nowhere to put the per-mesh fields.
  - Nothing outside this repo reads the format yet, so the change costs nothing.
- **Oracle:** `dump_mesh.py` adds the same fields from `Key.use_relative`, `Key.eval_time`,
  `ShapeKey.mute`, `.interpolation` and `.frame`. `compare.py` compares them exactly.

## 2. Face maps

Face maps were a list of names on each object (`Object.fmaps`, of type `bFaceMap`), plus an
int layer per mesh (`CD_FACEMAP`, face domain, -1 meaning "none"). Blender 4.0 (file
version 400.34) converts them. From reading Blender 5.3, the result is:

- **`face_maps`** (face, int32): the layer's values, unchanged. It is not created if the
  name is already taken, or if the layer has no data.
- **One face bool per value that occurs** (other than -1). It is true on the faces with that
  value.
  - **Its name:** take the first object in file order whose `data` is this mesh. Map `v`
    is named after that object's `v`-th face map (the `fmaps` list, counted from 0).
  - **If there is no such object or no `v`-th face map**, or the name is already taken,
    the attribute keeps its temporary name `.temp_face_map_<v>`.
- **Version gate:** files before 400.34. A later file cannot hold a `CD_FACEMAP` layer.

**How to check it without a corpus file.** No corpus file has face maps, and only Blender
5.3 is installed, so no file with face maps can be made in Blender. The plan is to make
one by patching a scratch copy of a corpus file:

- **Copy:** a 2.8x file with a face set layer, copied to the scratch folder. Never into
  the repo, and the original is never touched.
- **Values:** change that layer's `type` from 42 (face sets) to 9 (`CD_FACEMAP`).
- **Names:** point the object's `fmaps` ListBase at its `defbase` list. `bDeformGroup` and
  `bFaceMap` both start with `next`, `prev` and `char name[64]`.
- **Run:** the oracle on the patched copy.

If Blender rejects the patched file, the face-map rule ships with a synthetic unit test
only. It is then marked unverified in `docs/data-model.md`.

## Tests

- **`test_export_mesh`:**
  - a synthetic mesh with a face map layer and an object with two face maps;
  - a shape key mesh with `mute`, a non-linear `interpolation`, and absolute keys.
- **Oracle:** rerun the full corpus, since the shape key format change touches every mesh
  that has keys.

## Pressure test (2026-12-02)

A fresh subagent tried to falsify the plan. It read Blender 5.3's source and ran Blender
on patched scratch copies of corpus files (E1 to E5).

### Survived

- **Shape keys:** `mute` is flag bit 0, the four interpolation values, `eval_time` =
  `ctime` unscaled, `relative` = `Key.type` bit 0. Versioning does not touch any of
  them.
- **Face map values:** -1 is skipped, and every other value (negatives too) gets
  `.temp_face_map_<v>`. A layer without data is not converted.
- **Face map layer position:** the first `CD_FACEMAP` layer is used wherever it sits.
- **Version gate:** 400.34.
- **Oracle method:** linking and opening give the same face-map result, so the oracle's
  linking method holds.

### Broke, and how the plan changed

1. **`face_maps` (int32) is not visible in 5.3.**
   - The cause: the conversion runs in an after-linking step. By then the 501.19 move
     from CustomData to attribute storage has already happened. So the int layer lands in
     CustomData, where 5.3 never looks.
   - The int attribute is no longer exported.
2. **A taken `face_maps` name stops the whole conversion,** not just the int attribute.
   Vertex group names count as taken. Now nothing is converted, with a warning.
3. **Naming is not "first object wins".** Every mesh object using the mesh renames, in
   file order, so later objects fill in indices that earlier ones left.
4. **A rename fails in more cases than "name taken":**
   - an empty name;
   - a builtin of another domain or type, even when that attribute does not exist;
   - a vertex group name;
   - an earlier rename.

   `sharp_face` and `face_maps` succeed. The rename rule is now Blender's, case by case.
5. **`frame` is `pos * 100`,** computed in float32, as Blender's RNA does.
6. **The patched-file method crashed Blender** (a double free, because `fmaps` and
   `defbase` shared their nodes). The subagent instead inserted new `bFaceMap` blocks after
   each object, and Blender loads those files cleanly.
7. **A bug in milestone 5:** a 5.3 file that was converted and saved keeps the hidden int
   layer as a `PROP_INT32` in CustomData, and blendex exported it.
   - Generic layers in CustomData are now ignored from 501.19 on, with a `stale_layer`
     warning.

### Also from the review

- **A Key without blocks:** `shape_keys` is `{..., keys: []}`, not `null`.

## Result

- **Patched face-map files:** all five match Blender 5.3 exactly. They cover:
  - E1: a shared mesh, negative and out-of-range values;
  - E2: builtin, empty and duplicate names;
  - E3: a taken `face_maps`;
  - E4: a vertex-group collision;
  - the E1 copy re-saved by 5.3 (the stale layer).
- **The patcher is `tests/oracle/face_maps/`:** `run.py` holds the cases, patches the
  copies into `build/oracle/face_maps/`, and runs the oracle on each.
  - The patched files are never in the repo, because they derive from private corpus
    files.
  - Each case also lists the face-map attributes blendex must output, so a case cannot
    pass with both sides showing nothing.
  - E5, the `defbase`-sharing method that crashed Blender, was dropped.
- **`test_export_mesh`** covers face maps (sorted face order, a non-mesh object, a taken
  name) and the new shape key fields on an absolute Key.
