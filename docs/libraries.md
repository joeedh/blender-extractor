# Linked libraries

A `.blend` file can link IDs from other `.blend` files, its *libraries*. The linking file
then holds only a placeholder for each linked ID: its type and name, and which library it
comes from. blendex follows those placeholders into the library files, as Blender does
when it loads the file, so queries and exports can reach the linked data.

The design, and the Blender behaviour it reproduces, is in
[plans/m11-libraries.md](plans/m11-libraries.md).

## Finding library files

- **Paths:** a library's path is the one its `Library` ID stores.
  - `//` means "relative to the file that stores this path". For a library of a library,
    that is the library's own folder, not the main file's.
  - `\` is read as `/`, and `.` and `..` segments are resolved.
  - On Windows (a path with a drive letter), paths compare case-insensitively, so
    `//RIG.blend` and `//rig.blend` are the same file.
  - A path whose `..` climbs above its root cannot be resolved. That library is `failed`.
- **Finding the ID:** the library file's first ID with the placeholder's type and name. A
  Grease Pencil placeholder (`GP`) also matches a legacy Grease Pencil (`GD`) from a file
  older than 4.3, as Blender's versioning does.
- **Which IDs:** the ones Blender loads.
  - The walk starts from the main file's placeholders, except weak links
    (`ID_FLAG_INDIRECT_WEAK_LINK`).
  - It follows the pointers of each linked ID's data, and goes on through the placeholders
    of library files, so a library's own libraries count too.
  - It skips the pointers Blender's loader skips. These are the ID list links (`next`,
    `prev`), runtime pointers, owner and loopback pointers such as `Key.from`, and view
    layer bases.
  - A placeholder that leads back to the main file loads nothing (`main_file`).
- **Missing data:**
  - A library that is not there is `missing`, and its IDs stay placeholders.
  - An ID the library does not have is `missing_id`.
  - Neither is an error.

## Library states

| Status | Meaning |
|---|---|
| `open` | the file was read |
| `missing` | no file at that path (on disk, or not provided by JavaScript) |
| `failed` | the file is there but did not open, or its path cannot be resolved; `message` says why |
| `not_opened` | following is off (`--no-libraries`) |

## Labels

Wherever blendex names a library (`$library`, the `library` of references and export
entries, `path` in `$libraries`), it uses Blender's display path. This is the path relative
to the main file.

- **A library the main file links** keeps its path exactly as the main file stores it,
  backslashes included (`//..\Female1.blend`).
- **A library reached only through another library** gets `//` plus its path from the main
  file's folder, with `/` (`//../ToonShadingTests.blend`).
- **Absolute paths** stay as stored.

## Queries

- **On by default.** `--no-libraries` turns following off. No library file is then
  opened, and placeholders behave as before milestone 11.
- **Pointers and sources follow placeholders.**
  - A linked ID reached through a pointer becomes the ID in its library, with
    `"$library": label`.
    - Example: `object["Hero"].data.totvert` works when the mesh is linked.
  - So does a linked ID selected from a source. `mesh[*]` lists the same IDs as without
    libraries (the main file's own and its placeholders), but the linked ones now read
    as full IDs.
  - Selection still happens first:
    - `mesh["Body"]` still means a local mesh, and the error for a linked one says to use
      `lib:`;
    - `mesh[lib:'rig.blend':'Body']` matches the main file's placeholder, then follows it.
- **A placeholder that cannot be followed** stays a placeholder.
  - It is written with `"$unresolved"`, set to `"missing_library"`, `"missing_id"` or
    `"main_file"`.
  - Steps into its members find nothing, as before.
- **References** to IDs in a library carry `"library": label`. This includes references
  from one library ID to another ID of the same library.
- **`$libraries`:** one value per library that Blender would open for this file.
  - Fields: `{"path", "resolved", "status", "message"?}`. `path` is the label,
    `resolved` the absolute path, `message` the reason for `missing` or `failed`.
  - With `--no-libraries`, it gives the main file's own libraries, `not_opened`.
- **`$linked`:** every ID Blender would load from the libraries, of every type, in the
  order the walk finds them. Each is the ID in its library file.
  - Shape keys, images, actions and the rest are included.
  - With `--no-libraries`, it is empty.
- **`| export(KIND)`** on a followed ID exports it from its library file.

```
blendex query Scenes/Scene1.blend '$libraries[*].status'
blendex query Scenes/Scene1.blend '$linked[*].name'
blendex query Scenes/Scene1.blend 'object["Female1_proxy"].proxy.data.bonebase | len'
```

## Exports

```
blendex export KIND FILE [NAME...] --linked
```

- **Entries:** `--linked` exports, after the main file's own IDs, every ID of the document's
  kinds that Blender would load from the libraries.
  - Each is exported from the library file that holds it, and carries
    `"library": label`.
  - Mesh documents get meshes; object documents get objects and collections; armature
    documents get armatures; material documents get materials and shader node groups.
- **References inside them** (IdRefs) use labels. A reference to an ID local to the entry's
  library is `{"name", "library"}`, not a bare name.
- **`libraries`:** the document gets a `libraries` list, `{"path", "status", "message"?}`,
  with the same libraries as `$libraries`.
- **`linked` is unchanged.** It still lists the main file's placeholders and library
  overrides, so an ID can appear both there and as an exported entry.
- **Named exports:** `NAME...` selects the main file's IDs only. The linked entries are
  still added.
- **With `--no-libraries`,** `--linked` adds nothing, and every library is `not_opened`.

## TypeScript

The wasm module has no file system, so library files come from JavaScript:

```ts
using file = bx.open(bytes, 'C:/blender/characters/Scenes/Scene1.blend')
await file.loadLibraries(async (path) => (existsSync(path) ? readFileSync(path) : null))
file.query('$libraries[*].status')
file.exportObjects([], {linked: true})
```

- **The name given to `open` is the main file's path,** used to resolve `//`. It needs a
  folder deep enough for the file's `..` segments, or those libraries are `failed`.
- **`loadLibraries(load)`** calls `load(path)` for each library file needed, with the
  resolved path. It repeats until nothing more is needed, because a provided library can
  need libraries of its own. Return the bytes (raw, gzip or zstd), or `null` for missing.
- **Lower level:**
  - `libraryRequests()` lists the paths needed but neither provided nor refused;
  - `provideLibrary(path, bytes | null)` answers one.
- **Before any library is provided,** every library is `missing`.
- **Exports:** `linked: true` in the export options does what `--linked` does.

## Checking against Blender

`python tests/oracle/libraries/run.py [FILE...] [--verbose]` runs on the 16 corpus files
that link libraries.

- **Which IDs:** Blender 5.3 opens each file and lists the linked meshes, objects,
  collections, armatures, materials and shader node groups it loaded. `export --linked`
  must give the same set.
- **What they hold:** each linked entry must equal blendex's export of that ID from its
  library file opened directly, apart from library labels.
- **What it skips:** IDs that Blender's versioning creates while loading (geometry node
  groups such as `Auto Smooth`) are not shader groups, so they don't enter the comparison.
