# Normalized data model: objects, collections, scenes and armatures

This continues `data-model.md`, which covers meshes and the general rules. As there, the
model is what Blender 5.3 shows after it loads the file, whichever version wrote it.

## `blendex export object` and `blendex export armature`

```
blendex export object   FILE [NAME...] [--compact] [--linked] [--no-libraries]
blendex export armature FILE [NAME...] [--compact] [--linked] [--no-libraries]
```

- **Which IDs:** as for meshes. Without names, every object (or armature) stored in FILE
  with its own data; with names, each must be one of those, or the command fails.
- **In a query:** `| export(object)` and `| export(armature)` write the same model per
  value, for example `object[type == 25] | export(object)`.
- **No buffer mode:** these documents hold no bulk arrays.
- **`--linked`:** also exports the objects and collections (or armatures) Blender would
  load from the file's libraries, each with `"library"`, and adds a `libraries` list
  ([libraries.md](libraries.md)). IdRefs inside a linked entry carry its library.

```json
{
  "file": "...", "blender": "2.82.7",
  "objects": [ Object, ... ],
  "collections": [ Collection, ... ],
  "scenes": [ Scene, ... ],
  "linked": [ ... ]
}
```

```json
{"file": "...", "blender": "2.82.7", "armatures": [ Armature, ... ], "linked": [ ... ]}
```

- **`linked`:** as for meshes: linked objects and library overrides, which have no data
  of their own in the file.
- **References to other IDs** (IdRef) are a name for an ID stored in the file, or
  `{"name", "library"}` for a linked one. A missing reference is `null`.
- **Matrices** are 4 rows of 4 numbers, as `mathutils.Matrix` prints them.
- **Enum values** are the words Blender's Python API uses, lowercased (`"subsurf"`,
  `"copy_transforms"`). A value Blender 5.3 doesn't know is written as its number.

## Object

| Key | Meaning |
|---|---|
| `name` | the object's name |
| `type` | `mesh`, `curve`, `surface`, `font`, `meta`, `armature`, `lattice`, `empty`, `light`, `camera`, `speaker`, `light_probe`, `greasepencil`, `curves`, `pointcloud`, `volume` |
| `data` | `{"kind", "name"}`: the data ID's type word (as in queries) and an IdRef; `null` for an empty |
| `parent` | `null`, or `{"object", "type", ...}`; `type` is `object`, `armature`, `lattice`, `vertex`, `vertex_3` or `bone`, with `bone` (a name) or `vertices` (indices) where they apply |
| `parent_inverse` | the stored parent inverse matrix |
| `rotation_mode` | `quaternion`, `axis_angle`, or an euler order such as `xyz` |
| `location`, `rotation_euler`, `rotation_quaternion`, `rotation_axis_angle`, `scale` | the transform; `rotation_axis_angle` is (angle, x, y, z) |
| `delta_location`, `delta_rotation_euler`, `delta_rotation_quaternion`, `delta_scale` | the delta transform |
| `matrix_basis` | the local matrix, `T(loc + dloc) · Rδ · R · S(scale ⊙ dscale)` |
| `matrix_world` | computed by blendex: see below. `null` where blendex can't compute it |
| `saved_world` | the world matrix as last saved (files up to 4.1), or `null` |
| `visibility` | `{"viewport", "render", "select"}`: the object's own flags, not its collections' |
| `instance_type`, `instance_collection` | `none`, `verts`, `faces` or `collection`, and the instanced collection |
| `material_slots` | `[{"material", "link"}]`; `link` is `object` or `data` |
| `modifiers` | `[{"name", "type", "show_viewport", "show_render"}]`, plus `"added_on_load": true` on modifiers Blender adds when it loads the file |
| `constraints` | `[{"name", "type", "enabled", "influence"}]` |
| `animated` | the object has an action, drivers or NLA tracks |
| `pose` | for an armature object, one entry per bone in bone order (below); otherwise `null` |
| `warnings` | `[{"code", "message"}]` |

### World matrices

- `matrix_world` is `parent world × parent_inverse × matrix_basis`, from the stored
  values, through the whole parent chain.
- **Bone parents** use the bone's saved pose matrix, moved to the bone's tail (or along
  the bone by the object's head-tail factor, from 5.2). With relative parenting, the
  channel matrix is used instead.
- **It is the rest of the story only where nothing moves the object.** Constraints,
  animation, drivers and rigid bodies change the evaluated matrix. blendex doesn't
  evaluate them, so such an object (and every object below it) gets a `not_evaluated`
  warning, and its `matrix_world` is the unevaluated one.

### Pose bones

| Key | Meaning |
|---|---|
| `name` | the bone's name |
| `rotation_mode`, `location`, `rotation_*`, `scale` | the pose transform |
| `matrix_basis` | the pose bone's local matrix |
| `custom_shape` | IdRef of the custom shape object, or `null` |
| `color` | as a bone color (below) |
| `constraints` | as for objects |

Blender rebuilds the pose from the armature on load: one channel per bone, in bone
order. A stored channel without a bone is dropped, and a bone without a channel gets a
default one. The export does the same.

### Modifiers Blender adds on load

| Files before | What Blender adds |
|---|---|
| 300.35 | "Realize Instances 2.93 Legacy" (a Nodes modifier) after each Nodes modifier that has a node group and is followed by a modifier of another type |
| 402.22 | "Auto Smooth" (a Nodes modifier) on meshes that used auto smooth and have no custom normals; at the end of the stack, or before the last modifier when that is a Weighted Normal modifier with Keep Sharp. Names that are taken get `.001` |

## Collection

- `{"name", "objects", "children", "hide_viewport", "hide_render", "instance_offset"}`.
- `objects` and `children` are IdRefs, in stored order.
- Every collection stored in the file is listed, without library overrides.

## Scene

- `{"name", "objects", "children"}`: the objects and child collections of the scene's
  master collection.

## Armature

`{"name", "bones", "collections", "active_collection", "warnings"}`.

### Bones

Depth-first, each bone before its children, as Blender's `Armature.bones` lists them.

| Key | Meaning |
|---|---|
| `name`, `parent` | the bone's name, and its parent's (or `null`) |
| `head`, `tail`, `roll`, `matrix` | the rest position, in armature space |
| `length` | the bone's length |
| `use_deform`, `use_connect`, `inherit_rotation`, `use_local_location`, `use_relative_parent` | flags |
| `inherit_scale` | `full`, `fix_shear`, `average`, `none`, `none_legacy` or `aligned` |
| `envelope` | `{"distance", "weight", "head_radius", "tail_radius"}` |
| `bbone_segments` | B-bone segments |
| `collections` | names of the bone collections the bone is in |
| `color` | a bone color |

- **Head radius:** in files before 405.57, Blender sets a connected bone's head radius
  to its parent's tail radius on load.
- **Files from before 2.81** stored "don't inherit scale" as a flag; it becomes
  `none_legacy`.

### Bone collections

- `{"name", "parent", "visible"}`, in Blender's order; `parent` is a name or `null`.
- **From 4.0** they are stored in the file. The hierarchy is stored from 4.1.
- **Before 4.0** Blender converts bone layers and bone groups on load:
  - One collection per used layer, named "Layer N", or "Layer N - name" when the
    armature has a `layer_name_<N-1>` property. It is hidden when the layer was hidden.
  - Then, for each armature object using the armature, one hidden collection per bone
    group (even an empty one), holding the group's bones.
  - A name already taken gets `.001`, `.002`...
- `active_collection` is the active collection's name, or `null`.

### Bone colors

- `{"palette"}`, with `palette` one of `default`, `theme01` to `theme20`, or `custom`.
- `custom` adds `{"custom": {"normal", "select", "active"}}`, each an RGB triple in 0..1.
- **Before 4.0**, colors came from bone groups. When one object uses the armature, the
  group's color goes to the bones. When several do, it goes to each object's pose bones,
  and the bones keep the default.

## Warnings

| Code | Meaning |
|---|---|
| `not_evaluated` | constraints, animation or physics move the object (or a parent); `matrix_world` is unevaluated |
| `parent_cycle`, `bad_parent` | the parent chain loops or points at something that isn't an object |
| `vertex_parent`, `path_parent` | the parent is a vertex or a curve path, which blendex doesn't evaluate |
| `bone_parent` | the parent bone was not found |
| `pose_not_saved` | the parent bone's pose matrix was never computed in the file |
| `proxy` | a proxy object; Blender replaces proxies with library overrides on load |
| `grease_pencil_legacy` | a 2.x grease pencil object, which Blender converts on load; its modifiers aren't converted here |
| `unknown_type`, `unknown_modifier` | an object or modifier type number Blender 5.3 doesn't have; written as the number |

## Checking against Blender

`tests/oracle/scene/` checks both exports against Blender 5.3:

- `dump_scene.py` opens the file in Blender and writes objects, collections, scenes and
  armatures in this model.
  - **World matrices** come from each view layer's depsgraph, after un-hiding every
    collection and object in memory so Blender evaluates them all.
- `compare.py` compares every key Blender writes, with floats within 1e-5 relative.
  - It skips `matrix_world` where blendex warns `not_evaluated`.
  - It skips files with proxies, which Blender rebuilds from library files.
- `run.py` runs the 10 MVP files by default; `--coverage` adds every file with an
  armature or from 4.0 on, and `--all` the whole corpus. It skips two files Blender 5.3
  crashes on.

```
python tests/oracle/scene/run.py --all
```
