# Milestone 11: following linked libraries

Status: done, 2026-12-03. Pressure-tested before implementation (results at the end);
the design below is the corrected one. "As built", before the pressure test section, lists
where the implementation differs from it. User-facing behaviour: `docs/libraries.md`.

## Goal

A file that links data from other `.blend` files (libraries) should be readable as Blender
reads it, with the linked data in reach:

- **Queries** follow a linked ID into its library file. `object["Hero"].data.totvert` works
  when the mesh is linked, and `$libraries` lists the library files and whether they open.
- **Exports** can include linked IDs (`--linked`), exported from the file that holds their
  data, with every linked ID Blender would load, not only the ones the main file names.
- **The TypeScript API** gets library files from JavaScript, which may fetch them
  asynchronously.

Out of scope:

- Library overrides stay listed, not exported. Blender rebuilds them from their reference
  and applies override operations; that is its own milestone.
- Proxies (Blender converts them to overrides on load) stay unsupported.
- Group nodes keep their stored sockets, as for local groups (milestone 9). The
  `linked_group` warning stays.
- IDs that Blender's versioning creates while loading a library (the `Auto Smooth` and
  `Realize Instances 2.93 Legacy` node groups, Grease Pencil v3 objects converted from
  legacy ones) are not invented.
- Packed libraries (5.x "archive" libraries) and the seek-table/mmap item of the old
  milestone 11.

## Facts the design rests on

From Blender's source (`C:/dev/blender/main`, 5.3), Blender 5.3 itself, `blendex`, and the
corpus. The pressure test (end of file) checked them; this section is the corrected
version.

### The corpus

- 16 corpus files link libraries. Scene files link many objects: `Scene1` has 872 linked
  objects and 4 linked armatures, from 4 libraries, but no linked meshes. Their meshes are
  only reachable through the linked objects.
- **Every stored library path is relative** (`//X.blend` or `//..\X.blend`, backslashes).
  - The path is `Library.name`, which `BlendFile::library_path` reads. The absolute paths
    some files also hold (`filepath` in 2.83, `filepath_abs` in 2.90+) are the save-time
    absolute path, which Blender ignores; some are stale (`C:\blender\Female1.blend`).
  - Trap: `query 'library[*].filepath'` on a 2.83 file returns that stale absolute path,
    because the query prefers the file's own member name.
- **Four library files are missing**: `MaleShonen.blend`, `Female1NonToon.blend`,
  `Head2B.blend`, `MaleShonen3.blend`. Five linking files have no library present at all
  (`LineDrawTest1`, `Scene2`, `Scene2 backup 1`, `StoryBoardTest3`, `Test Male Shonen3`),
  and `Scene1` has 3 of its 4 missing.
- Six library files are actually present and walked: `Ace`, `Jeff`, `Female1`,
  `ToonShadingTests`, `ToonShaders`, `MaleShonen2`. All are uncompressed.
- There is a cycle: `Female1` links from `ToonShadingTests`, which links from `Female1`.
- `AceScene` and `JeffPoses1` hold library overrides (21 and 28 objects); `Scene1`,
  `LineDrawTest1` and `ParasolTest` hold proxies (4, 1, 1).

### How Blender finds library files

- **Path base** (`direct_link_library`, `readfile.cc:2601`): a stored path is made
  absolute against the file that stores the `LI` block (`fd->relabase`), which for a
  library is that library's own absolute path. `BLI_path_abs` turns `\` into `/`, then
  `BLI_path_normalize` collapses `..` and duplicate separators.
  - `//` at the start means "this file's folder". Any other path is used as stored.
- **Same file**: two libraries are the same file when their absolute paths compare equal
  with `BLI_path_cmp`, which ignores case on Windows.
- **Display path**: after loading, Blender rewrites every relative library path to be
  relative to the *main* file (`fix_relpaths_library`, `BLI_path_rel`), with `\` on
  Windows. Absolute paths stay as stored. So `library.filepath` in Python is relative to
  the main file, even for a library that only another library links (`Scene1` shows
  `//..\ToonShadingTests.blend`, reached through `Female1`).

### How Blender finds a linked ID in its library

- By type code and name, in a map of the library file's ID blocks
  (`read_file_bhead_idname_map_create`, `readfile.cc:553`). Only linkable types are in it:
  not link placeholders (`ID`), `KE`, `LI` or `WM`. So a name never resolves to the
  library's own placeholder.
- The map keeps the first block of a name (`Map::add` does not overwrite).
- A `GP` name that is not found is tried again as `GD` (`find_bhead_from_idname`), for
  Grease Pencil linked from a library older than 4.3.
- A name that is not found gives a "missing" ID (empty placeholder data).
- Pointers inside a library's IDs can point to that library's own placeholders, for data
  it links from further libraries. Following one is the same lookup, one file further on.
- **A placeholder that leads back to the main file is not loaded.** Blender's expand
  matches the main file as a library and warns "LIB: Data refers to main .blend file"; the
  pointer ends up null (checked with `ToonShadingTests` as the main file).

### What Blender loads

- Every placeholder in the main file is loaded from its library, except those flagged
  `ID_FLAG_INDIRECT_WEAK_LINK` (`1 << 11` in `ID.flag`), which only load if something
  else reaches them. The corpus has none.
- Then Blender "expands" each loaded ID (`expand_cb`, `readfile.cc:5347`): every ID it
  points to is loaded too, through `BKE_library_foreach_ID_link`, recursively, across
  libraries. The expand skips:
  - embedded IDs (they are part of their owner) and the `owner_id` of embedded data;
  - weak links: view-layer `Base.object` and `LayerCollection.collection`, workspace
    `pin_scene` and `sequencer_scene`, viewer paths;
  - loopbacks: `Key.from`, `Object.proxy_from` (and runtime-only ones that are not
    saved).
- Missing IDs are pruned after override resync, so `bpy.data` omits them
  (`AceScene`'s `OBPlane`; the 219 object placeholders of the proxy files whose library is
  missing).
- Checked: a generic pointer walk with the skips above matches the linked IDs of
  `bpy.data` on all 16 files, apart from the versioning-created IDs listed under "Out of
  scope".

## Design

### Library set (`src/blend/libraries.*`)

- `Libraries` owns the library files; the main `BlendFile` is borrowed and must not move
  while the set exists (the CLI attaches it after its last move; the bindings' `Blend` is
  heap-allocated).
  - Entry 0 is the main file. Each entry has a normalized absolute path (the key), a label,
    a state (`unopened`, `open`, `missing`, `failed` with a message) and its `BlendFile`,
    heap-allocated so views into it stay valid.
  - `int entry_for(const BlendFile &f, int32_t li_block)`: resolves the `LI` block's
    stored path (`library_path`, never `filepath`) against entry `f`'s path and finds or
    adds the entry. Opening is separate and lazy.
  - `const BlendFile *open(int entry)`: opens on first use through a `LibraryLoader`.
  - `Followed follow(const BlendFile &f, int32_t placeholder)`: the library entry and the
    real ID block, or why not: `missing_library`, `missing_id`, or `main_file` (the
    library is entry 0). Lookup by `id_code` and name among the library's linkable ID
    blocks, first wins, with the `GP` → `GD` retry.
  - `std::string_view label(int entry)`: the path as the main file stores it, when the
    main file has an `LI` block for that library; otherwise `//` plus the path relative to
    the main file's folder, with `/` separators. This is Blender's display path up to
    separators.
- **Path normalization** (`src/blend/lib_path.*`, pure functions, unit-tested):
  - `\` becomes `/`; `//` at the start is replaced by the base file's folder; `.` and `..`
    segments collapse; repeated separators collapse.
  - A `..` that climbs above the root is an error (the library is `failed`), not dropped.
  - Key comparison ignores ASCII case when the path has a drive letter; elsewhere it is
    exact.
  - The CLI makes the main file's path absolute before it becomes a key.
- **Loaders:**
  - Native: reads the file from disk (`BlendFile::open`, which also inflates gzip and
    zstd). A missing file is `missing`.
  - Provided (wasm, and tests): bytes registered by key; anything not provided is
    `missing` (or, in wasm, a request, below).
- Each `BlendFile` gets a non-owning pointer to its set and its entry index, so code that
  holds only a `BlendFile` (IdRef writers, materialize) can label references.

### ID closure (`src/blend/links.*`)

- `collect_linked(Libraries&, Vector<LinkedId>&)` returns every ID Blender would load from
  libraries: a breadth-first walk from the main file's placeholders (skipping those with
  `ID_FLAG_INDIRECT_WEAK_LINK`).
  - For each found ID (file, block), scan every typed block in its owner run. For each
    pointer member (nested structs and arrays included, from a per-SDNA table of pointer
    offsets), resolve the value as an ID pointer in that file.
  - A `**` member's target block holds pointers (`Mesh.mat`, `Object.mat`): scan its
    elements too.
  - Skipped members: the `ID` header's `next`, `prev`, `newid`, `lib`, `orig_id` and
    `py_instance` (not `properties` or `override_library`); any `owner_id`; and the weak
    and loopback members listed under "What Blender loads", as a small (struct, member)
    table.
  - A target that is a real ID in the same file is added; a placeholder is followed to
    the next library (and dropped when it leads to the main file); `LI` targets and the
    ID's own block are ignored.
  - Each (entry, block) is visited once, which also ends cycles.
- The set of libraries the walk opened is "the libraries the file needs". `$libraries`
  and the TS requests use that set, not every `LI` block reachable from every library
  (`Head2BToon` needs only `ToonShaders`, not the files `ToonShaders` itself links).
- The pointer table is cached per file (built on first use).

### Queries

- Each `Item` records its file where its views don't: `Target` gets a `file` pointer, and
  items holding block indices or offsets (`PrimElem`, `Raw`, `Export`) get one in `Item`.
  `Evaluator` reads the item's file wherever it now reads `file_` for that item.
- **Following** (on unless `--no-libraries`): a placeholder reached through an ID pointer,
  or selected by a source (after selection, so `mesh["Body"]` still means a local mesh and
  `lib:` still matches the main file's placeholders), becomes the followed ID's struct in
  the library file. When following fails, the placeholder stays, and is written with
  `"$unresolved": "missing_library"`, `"missing_id"` or `"main_file"`.
- **Output:** an ID from a library is written with `$library` (its label), as placeholders
  are now. References to IDs in a library carry `"library"`, using labels.
- **`$libraries`:** runs the closure, then one item per library it needed:
  `{"path", "resolved", "status", "message"?}`.
- `mesh | count` and `mesh[*]` list the same IDs as before (local and linked placeholders
  of the main file); only the linked ones now read as full IDs.
- `export(...)` on a followed ID exports it from its library.

### Exports

- `--linked` (CLI), `linked: true` (TS): after the local IDs, every ID of the document's
  kinds in the closure, exported from its library file, each with `"library": label`.
  - Mesh documents: meshes. Object documents: objects and collections. Armature
    documents: armatures. Material documents: materials and the node groups they use.
  - IdRefs inside such an entry use labels: a reference to an ID local to its library
    gets that library's label.
  - A `libraries` list (path, status, message) appears with `--linked`.
- `linked` (the list of IDs with no data in this file) is unchanged.
- `--no-libraries` never opens a library file; `--linked` then exports nothing extra and
  `libraries` reports `not_opened`.

### TypeScript

- The main file's path, for `//`, is the `name` given to `open`. It must be a path with
  a folder deep enough for the file's `..` segments; otherwise those libraries are
  `failed`.
- `Blend.libraryRequests()`: runs the closure with what has been provided, and returns the
  keys (resolved paths) it needed but did not have. `Blend.provideLibrary(key,
  InputBuffer | null)` supplies bytes, or marks one missing.
- `BlendFile.loadLibraries(load: (path) => Uint8Array | null | Promise<...>)`: asks for
  requests until there are none (provided libraries can need further ones).

## Testing

- **Unit:** `test_libraries` on synthetic files from `blend_builder`:
  - path normalization (backslashes, `..`, case with and without a drive letter, climbing
    above the root);
  - lookup: first of two names, placeholders and `KE` skipped, `GP` → `GD`, missing ID,
    missing library, a placeholder leading back to the main file;
  - a two-file cycle; a three-file chain through a library's own placeholder; labels;
  - the closure on a small graph with a `**` member, `ID.next`/`prev` chains that must
    not be followed, a `Key.from` loopback, and a weak-link root.
- **Query tests** in `test_query`: following through an ID pointer, `$libraries`, a missing
  library's `$unresolved`, `--no-libraries`.
- **Oracle** (`tests/oracle/libraries/run.py`), on the 11 corpus files with at least one
  library present (the other 5 are run too, to check the `missing` reports):
  - Blender opens the file and lists the `bpy.data` meshes, objects, collections,
    armatures, materials and node groups that have a library and are not `is_missing`:
    (library path, name).
  - blendex `export KIND FILE --linked` must list the same set (paths compared after
    normalizing separators), apart from the versioning-created IDs named above, which are
    listed in the script as expected.
  - Each linked mesh, object and material entry must equal blendex's export of that ID
    from its library file opened directly (which the other oracles check against
    Blender), apart from `library` and IdRef labels.
- **TS:** `loadLibraries` with an in-memory loader, a missing library, and `--linked`
  agreement with the CLI.

## As built

- **`$linked`** was added as a query source: every ID of the closure, of every type, read
  from its library file. It made the walk easy to compare with Blender during
  development, and it answers "what does this file pull in?". With `--no-libraries` it
  is empty.
- **The query tests** live in `test_libraries` with the unit tests, on the same three
  synthetic files, rather than in `test_query`.
- **`ProvidedLoader`** also has `refuse(key)`, for JavaScript's `null`. A refused key is
  missing and is not requested again. `Libraries::retry_missing()` sets `missing` entries
  back to unopened, so a library provided after a first request opens on the next call.
- **Labels** for libraries reached only through another library use `/`
  (`//../ToonShadingTests.blend`); Blender would show `\` on Windows. The main file's
  own libraries keep their stored paths, as planned.
- **The oracle** runs on all 16 linking files. The versioning-created node groups need no
  exception list, because they are geometry node groups and the material document lists
  shader groups only. Mesh arrays are compared elided (`--max-items 16`).
- **Results:** all 16 files match (meshes, objects, collections, armatures, materials and
  shader node groups). The TypeScript test checks that `loadLibraries` gives the CLI's
  `$libraries`, `$linked` and `--linked` exports on `Scene1`.

## Pressure test (2026-12-03)

A fresh subagent got the first version of this plan and the code, but not the reasoning.
It wrote its own Python `.blend` parser and closure, and compared it with Blender 5.3 two
ways:
- **A:** opening each of the 16 linking files;
- **B:** linking every OB, MA, NT, GR, ME, AR, IM and AC ID of 20 corpus files (2.80 to
  5.3) into an empty file.

### What survived

- **Path rules:** the path base, `//`, `\` and normalization, and case-insensitive
  comparison on Windows.
- **Name lookup:** by code and name, first wins, placeholders excluded, missing when not
  found.
- **Raw blocks:** only `**` targets among raw blocks need scanning (no misses in either
  experiment).
- **No false IDs:** no stale or runtime pointer produced a false ID. No file has
  colliding ID and DATA addresses.
- **Plan facts:** views carry their file. `BlendFile` can hold a back-pointer if it is set
  after the last move. Overrides and the cycle are as described.
- **The generic walk:** once corrected, it matches Blender exactly on all 16 files and on
  13 of the 20 link-everything files. The rest differ only by IDs that Blender's
  versioning creates.

### What broke, and how the plan changed

- **"Three path forms":** wrong.
  - Every stored path is relative. The absolute ones were the save-time `filepath`,
    which a query on 2.83 files returns.
  - The facts now say so, and the design reads `Library.name` only.
  - The stale-path unit case is gone.
- **Skipping only `lib`, `newid` and `orig_id`:** not enough.
  - `ID.next` and `ID.prev` chain sibling IDs, and following them added 2 to 9 extra IDs
    in 6 files (`MAToonTeeth.id.prev` → `ToonJacket` → ...).
  - Both are now skipped.
- **References back to the main file:** the plan followed them and reported 7 of
  `ToonShadingTests`' own IDs as linked. Blender leaves them null. They are now dropped,
  with `$unresolved: "main_file"`.
- **"Every main-file placeholder is loaded":** not quite.
  - Weak-link placeholders are skipped as roots.
  - Missing IDs are pruned, so the oracle compares only IDs that are not missing.
- **Expand skips:** weak and loopback members (`Key.from`, view-layer bases, and others)
  are now skipped. The corpus doesn't exercise them, so synthetic tests do.
- **Lookup:**
  - Restricted to linkable types.
  - Added the `GP` → `GD` retry.
- **Which libraries count:** `$libraries` and the TS requests use only the libraries the
  closure needs, not every transitive `LI` block.
- **Labels:** Blender shows `\` on Windows and recomputes every relative path. The label is
  now described as Blender's display path up to separators.
- **TS main path:** a `..` that climbs above the root is now an error, not collapsed. The
  CLI makes the main path absolute.
- **Oracle:**
  - Excludes versioning-created IDs.
  - Compares only IDs Blender doesn't report as missing.
  - States that 5 of the 16 files have no library present.
  - Experiment B (link everything into an empty file) is not part of the oracle: blendex
    has no empty main file to link into. The synthetic tests cover the walk instead.
