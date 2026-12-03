# Implementation plan: blendex

`blendex` is a C++ CLI, and a wasm-backed TypeScript library, that reads `.blend` files with
no Blender code linked in.

Status: implemented. Milestones 1 to 11 are done (see "Progress"); milestone 12 is
optional and was not requested. The design sections below are the plan as written. Where
a milestone changed the design, its record in `docs/plans/` describes what was built.

## Goals

- **Schema-driven reading.** Decode blocks through the SDNA schema embedded in the file
  itself. Nothing is compiled against Blender's headers.
- **Lazy data blocks** (the user's "delayed parsing of library blocks": Blender's data
  blocks, meaning IDs and the DATA blocks they own). Opening a file indexes the block
  headers and parses the SDNA, and nothing more.
  - An ID's pointer map is built the first time something inside that ID is dereferenced.
  - Struct contents are decoded only when a query or exporter reads them.
  - Reading one mesh therefore touches only that mesh's blocks.
  - Opening linked-library `.blend` files lazily is a separate, post-MVP feature
    (milestone 9 in this plan; built as milestone 11).
- **Query language.** A small path language for exploring any file, with output an LLM can
  read directly.
- **Exporters.** These map raw, version-dependent DNA data to a normalized,
  version-independent data model, documented in `docs/data-model.md`.
- **TypeScript API** built through litestl's binding system, compiled to wasm.

**MVP:** `blendex query` plus `blendex export mesh` (all attribute layers). Both must work on
the 10 oldest corpus files (listed in `CLAUDE.md`).

## Facts the design rests on

Sources: `C:/dev/blender/main` (5.3 alpha) and the litestl source. Checked against all 102
files in the corpus.

### Container format

- **Header.**
  - The legacy header is 12 bytes: `BLENDER` + pointer-size char (`_`=4, `-`=8) + endian
    char (`v`/`V`) + 3 version digits.
  - The new header is 17 bytes, `BLENDER17-01v0500`, and means 8-byte pointers,
    little-endian and `LargeBHead8`.
  - In the corpus, the two 5.x files use the new header. All others are `-v` with
    `SmallBHead8`.
- **Block headers (BHeads).**
  - Three variants: `BHead4` (20 B), `SmallBHead8` (24 B), `LargeBHead8` (32 B).
  - `LargeBHead8` has a different field order: `code, SDNAnr, old, int64 len, int64 nr`.
- **Compression.**
  - **gzip** (≤ 2.93): the corpus files have a plain 10-byte header. We parse the header
    ourselves, then inflate with miniz `tinfl`, which has no gzip wrapper.
  - **zstd** (≥ 3.0): independent frames, each with a content size, followed by a
    seek-table skippable frame. Frames don't align with BHeads, and a streaming decoder
    reads the whole file.
- **Size.** Uncompressed files reach 209 MB in the corpus (`Ace.blend`).
  - Native: holding the whole file in memory is fine.
  - wasm: memory is capped at 1 GB. The compressed input and the inflated buffer must not
    both be copied element by element (see the wasm section).
- **Block order.** Every corpus file starts `REND, TEST, GLOB, WM, DATA…`. `LI` blocks and
  their placeholders sit just before `DNA1`, which is always the second-to-last block
  (before `ENDB`).
- **SDNA.**
  - Layout: `NAME`/`TYPE`/`TLEN`/`STRC` sections, 4-byte aligned.
  - Struct size is the plain sum of member sizes, with no padding. This was verified on all
    102 files, so member offsets are running sums.
  - Pointer size comes from the header.
  - Map primitive types by **name** (`char uchar short ushort int int8_t int64_t uint64_t
    float double void bool`). `bool` and runtime types have TLEN 0 and occur only behind
    pointers.
- **Member-name shapes in the corpus:** `x`, `x[N]`, `x[N][N]`, `x[N][N][N]`, `*x`, `**x`,
  `*x[N]`, `*x[N][N]`, `*x[N][N][N]`, `(*x)()`. `(*x)()` also covers pointer-to-array
  members such as `float (*co)[3]`.
- **Raw blocks.**
  - Some DATA blocks are untyped: `SDNAnr == 0`, which is struct `raw_data` from 4.3 on and
    an unrelated struct (`Link`, later `DrawDataList`) before that.
  - Their lengths are padded to 4 bytes.
  - Raw blocks hold CD bool, paint-mask, face-set and face-map layers, MDisps displacement
    arrays, `Mesh.mat` pointer arrays, and strings.
  - **Their element type comes from the referring field** (a CustomData type, or the
    pointee's declared type), never from struct 0.
- **Names in files are the old static names.**
  - Examples: `Mesh.totvert`, `Mesh.pdata`, `Library.name` (the file path), the struct
    `Lamp`.
  - Older files also contain `Group`, `Screen` and `SceneLayer`.
- **Ownership and pointers.**
  - A DATA block belongs to the ID block that heads its contiguous run. This holds for
    every corpus file: no DATA block appears before the first ID, or after an `LI` or a
    placeholder.
  - ID `old` values are unique per file.
  - **DATA `old` values are scoped to their owning ID, in every version.**
    - Before 5.0 they are real addresses but are still not globally unique: `Jeff.blend`
      (4.2) reuses 18 of them across three `CA` IDs.
    - Inside one ID, duplicates also occur, with identical content (288 in
      `DragonPrincess.blend`).
    - Blender never resolves a DATA pointer across IDs.
  - Runtime pointers are saved too (for example `Mesh.edit_mesh`), as are cross-ID DATA
    pointers (for example `bPoseChannel.bone`). Both resolve to nothing: they are
    **dangling**, not errors.
- **Libraries.** An `LI` block is followed directly by its `ID` placeholders, which hold only
  an `ID` struct and have no DATA.
- **Version.** The major version comes from the header, the subversion from
  `GLOB`/`FileGlobal.subvstr`.

### CustomData type numbers are *not* in SDNA

- The `CD_*` enum is compiled into Blender. Several numbers have changed meaning over time:

  | Number | Older meaning | Newer meaning |
  |---|---|---|
  | 20 | `PREVIEW_MCOL` | `PROP_FLOAT4X4` (≥ 4.2) |
  | 22 | `TEXTURE_MLOOPCOL` | `PROP_INT16_2D` (≥ 5.0) |
  | 45, 46 | `HAIRCURVE`, `HAIRMAPPING` (≤ 3.1) | `PROP_INT8`, `PROP_INT32_2D` (≥ 3.2) |
  | 52 | — | `PROP_QUATERNION` (≥ 4.0) |

- Non-mainline builds add more types:
  - `DragonPrincess.blend` (3.3, build hash "unknown") has `typemap[55]` and unnamed type-52
    layers stored as `MIntProperty`.
  - `RetopoTest.blend` (3.0) has `typemap[53]`.
- **So the type table is keyed by (file version, `typemap` length), and every entry is
  checked against the data block's struct name.** A layer that is unknown or disagrees with
  its struct name goes to `unsupported`. It is never guessed.

### Mesh storage by file version

| Written by | Topology | Attributes |
|---|---|---|
| 2.80–3.6 | legacy `MVert`/`MEdge`/`MPoly`/`MLoop` CustomData layers | `MLoopUV`, `MLoopCol`, `CD_PROP_*`, `CD_BWEIGHT`/`CD_CREASE`, face sets, paint mask; `MDeformVert` |
| 4.0–4.5 | `.edge_verts`, `.corner_vert`, `.corner_edge` layers; `poly_offset_indices` raw | generic CustomData layers |
| 5.0+ | `Mesh.attribute_storage` | same; `MDeformVert`, `MDisps` and skin stay in CustomData |

- 3.4–3.6 still *wrote* the legacy structs, so the on-disk format changed at 4.0.
- **Coverage of the 10 MVP files.**
  - They contain: MVert, MEdge, MPoly, MLoop, MLoopUV, MDeformVert, `CD_PAINT_MASK` (raw),
    MDisps with GridPaintMask (`MarbleTest`, `HandModel`), `CD_CUSTOMLOOPNORMAL` as `vec2s`
    (`HandModel`, `NormalMapExample`), `Object.defbase` vertex groups (`Worm`, `BaseMesh2`,
    `NormalMapExample`), and `cd_flag` edge crease (9 meshes).
  - They do **not** contain shape keys, MLoopCol, face sets, face maps, bevel weights,
    `CD_PROP_*` layers, or `totface > 0`. The oracle set is widened to cover these (see
    Testing).
- **MFace-only meshes** come only from files written before 2.63 (the BMesh change). 2.80+
  writers zero `totface`. No corpus file has them, so they are post-MVP.

### litestl

- **Containers.**
  - Use `util::Vector<T,N>`, `Map<K,V,N>` and `String<Char,N>`, plus `std::span`.
  - Trap: `Vector::sort` tests `cb(a,b) < 0`, so a `bool` comparator compiles but sorts
    wrongly. `util/sort.h` uses the opposite convention.
- **Hashing.**
  - `uint64` keys are hashed with the high 32 bits dropped, which is bad for `old`-pointer
    maps.
  - String hashes are masked to 19 bits.
  - Fix this upstream.
- **Errors.**
  - `ValueOrErrors` carries compile-time tags only, with no payload such as a byte offset.
  - `ValueOrError` (singular) doesn't compile, and `SuccessOrError` is just a bool.
  - So we define our own `bx::Status{code, message, offset}` and `bx::Result<T>`, and fix
    `ValueOrError` upstream.
- **Using it as a submodule.**
  - Set `LITESTL_BUILD_TESTS OFF` (otherwise it fetches DTL from GitHub) and `BUILD_WASM`
    before `add_subdirectory(... EXCLUDE_FROM_ALL SYSTEM)`.
  - Its `include(CTest)` and cached `CMAKE_EXPORT_COMPILE_COMMANDS` leak into our project.
    That's harmless.
  - No target declares `cxx_std_20`, so we set it ourselves.
- **Include roots.**
  - litestl makes `extern/litestl` and `extern/` public include roots, which exposes the
    bare names `util/`, `io/`, `path/`, `math/`, `attr/`, `binding/` and `platform/`.
  - **Our directories must not use those names.** Ours are `fileio/`, `format/`, `blend/`,
    `value/`, `query/`, `model/`, `export/`, `cli/` and `bind/`.
- **io.**
  - There is no file opening, gzip or zstd.
  - `ByteReader` is a little-endian, forward-only cursor with no seek and no i32/f32
    reads. We write our own `EndianReader` for random access and can offer it upstream.
- **`path/path.h`** defines non-inline functions in the header (ODR errors) and splits on
  `/` only. Fix upstream, or don't use it.
- **Bindings.**
  - A returned `Vector<uint8_t>` becomes a `Uint8Array`. Byte input comes in as
    `std::span<const uint8_t>`; a `Vector<uint8_t>` argument is typed `number[]`.
  - Foreign dispatch, where JS implements a C++ interface, is synchronous, works on the
    main thread only, and can return bytes.
  - `gen_ts` is a test fixture, not a library, so we copy it (about 35 lines) or upstream a
    reusable one.
- **wasm.**
  - `build_files/wasm-clang.cmake` uses stock clang with wasi-sdk, target
    `wasm32-wasip1-threads`, as a reactor module.
  - `-pthread`, atomics and bulk-memory apply to every object. zstd and miniz compile
    under it.
  - The JS WASI shim has no `fd_read` or `path_open`, and thread spawn returns -1. So the
    wasm build reads **no files and spawns no threads**: all bytes arrive from JS.
- **Test harness.** It is `tests/test_util.h`, header-only. A consumer supplies `main`, a
  `tests/` include path, and `no_dialogs.cc` on Windows.
- **Environment.** `node configureEnv.mjs <cmd>` runs a command inside vcvars, and works
  from another repo. Its PATH is minimal (no git or python). `--fetch-deps` provides the
  wasi sysroot.

## Architecture

```
extern/litestl            submodule
extern/zstd               vendored decompressor only (BSD), ZSTD_DISABLE_ASM
extern/miniz              vendored tinfl (MIT)
src/fileio/               whole-file load, gzip header parse + tinfl, zstd stream, EndianReader
src/format/               header, BHead scan, SDNA parse, struct layouts, alias table, CD type table
src/blend/                BlendFile: block index, ID table, scoped pointer maps, views, libraries
src/value/                Value tree, JSON writer, elision policy
src/query/                lexer, parser, AST, evaluator
src/model/                normalized data model types
src/export/mesh/          mesh normalizer: source adapters + rules/
src/cli/                  blendex main and subcommands
src/bind/                 defineBindings, wasm_entry.cc, gen_ts.cc
ts/                       generated .ts + loader + node tests
tests/                    C++ unit tests, corpus tests, oracle scripts
docs/                     format.md, data-model.md, query.md, output-format.md
```

- Code lives in namespace `bx`. CMake targets are prefixed `bx_`.
- No exceptions on any target, so native and wasm behave the same. Errors are
  `bx::Result<T>`.

### Layer 1: bytes (`src/fileio`)

- `FileBytes::load(path)` (native only) and `FileBytes::adopt(buffer)` (wasm, or a caller
  that already holds the bytes).
  - If the data starts with gzip or zstd magic, it is inflated into one buffer and the
    compressed input is freed straight after.
  - mmap and seek-table random access can come later behind the same interface.
- `EndianReader{span, byte order}` provides random-access reads of `u8/i16/u16/i32/u32/
  i64/u64/f32/f64` at offsets.
  - Big-endian support costs one byte swap per read. The corpus has no big-endian files,
    so it is tested with synthetic data only.

### Layer 2: format (`src/format`)

- `parse_header` handles both header kinds and returns pointer size, endianness, version,
  and the BHead variant.
- `scan_blocks` is one linear pass. It records
  `BlockInfo{code, sdna_index, count, length, old_id, data_offset, owner}`.
  - `owner` is the ID that heads the current run of DATA blocks.
  - For a placeholder ID, the owner is the preceding `LI`.
  - A DATA block with no owner (never seen in the corpus) gets `owner = none`, and only
    `$blocks` can reach it.
- `Sdna::parse` builds the name/type/length/struct tables.
  - A `StructLayout` is computed per struct on first use. Each member has `name`,
    `type_index`, `kind` (primitive, struct, pointer, pointer array, function or
    array pointer), `array_dims` (up to 3), `offset` and `size`.
- `is_raw(block)`: true if `sdna_index == 0` and struct 0 is not the one the referring
  field expects, or the struct is named `raw_data`.
- `aliases.cc` is our own table mapping old (static) names to current names, for struct
  names and members. It lets queries use either `Mesh.totvert` or `Mesh.verts_num`; the
  file's own name wins.
- `cd_types.cc` holds the versioned CustomData type table described above.

### Layer 3: blend (`src/blend`)

- **`BlendFile`** owns the bytes, the block index, `Sdna`, the ID table (code + name →
  block), the ID map (`old` → ID block), and lazily built per-owner DATA maps.
  - Pointer resolution:
    - An ID pointer resolves through the ID map.
    - Any other pointer resolves through the *current owner's* map only. Within one owner,
      the first of any duplicate `old` wins, which is what Blender does.
    - A miss is reported as `Dangling{old}`.
- **`StructView{file, layout, bytes, owner}`** gives zero-copy access through `field(name)`,
  which returns a `FieldView`.
  - A `FieldView` can be read as a primitive, a fixed array, a string (char array), a
    nested struct, or a pointer.
  - `deref(as_type)` resolves to a `StructView` (using the block's struct, or `as_type`
    when the block is raw) or to a raw span.
  - `ListBase` fields can be iterated.
- **Lazy decoding.** Nothing is decoded until a view reads it.
- **Libraries** (`library.h`).
  - **MVP:** a placeholder dereferences to `LinkedId{library, code, name}`, shown as a
    `$ref` with a `library` key. The library file is not opened.
  - **Post-MVP (milestone 9):** follow placeholders into the library file. The details
    below cover that stage.
  - `LibraryResolver` is an interface:
    - The native version resolves `//` against the blend file's directory, opens the file,
      and caches it per absolute path.
    - The wasm version is a JS callback, through litestl foreign dispatch. It is
      synchronous, so JS must have the bytes ready, or answer "missing".
  - A missing library is not an error: queries show `{"$missing_library": path}`.
  - **As built (milestone 11, `docs/plans/m11-libraries.md`):** the interface is
    `LibraryLoader` (`DiskLoader`, or `ProvidedLoader` filled from JS ahead of time,
    not a synchronous callback). A placeholder that can't be followed is written with
    `$unresolved`, not `$missing_library`.

### Layer 4: values and text output (`src/value`)

- `Value` is a small tagged tree for output only: null, bool, int, float, string, array,
  object, typed bulk array, reference, dangling.
- A `Materializer` turns views into `Value` up to a depth limit.

### Layer 5: query (`src/query`) — see the grammar below

### Layer 6: exporters (`src/export`)

- **Migration design.** This is deliberately different from Blender's, which runs ordered
  version steps that mutate structs in memory.
  - We never rewrite old structs into a current layout. Each exporter has several **source
    adapters**.
  - Each adapter recognizes an on-disk storage shape **by schema**: for example, does
    `Mesh` have `attribute_storage`? Is a CD layer's resolved type `MVERT` with struct
    `MVert`?
  - It emits normalized attributes straight into the model.
  - Version numbers are consulted only where a meaning changed without a schema change.
    Each such rule is one small, documented function in `src/export/mesh/rules/`.
- **Mesh adapters.**
  - `LegacyStructs` (≤ 3.6)
  - `CustomDataGeneric` (4.x, and the generic layers in older files)
  - `AttributeStorage` (5.x)
  - `Deform` (`MDeformVert` and group names)
  - `ShapeKeys` (`Key`/`KeyBlock`)
- **Rules: changes in meaning that the schema does not show.** These were checked against
  the Blender 5.3 oracle.
  - **Creation conditions.**
    - Derived bool attributes (`.select_*`, `.hide_*`, `sharp_face`, `sharp_edge`,
      `uv_seam`, `.pn.*`) and `material_index` are emitted only if at least one element is
      set or nonzero.
    - `crease_*` and `bevel_weight_*` are emitted whenever their `cd_flag` bit is set, as
      byte/255 using float division.
  - **Null data.**
    - A null MVert data pointer means no `position` attribute.
    - A UV layer with null data is emitted with 0 elements.
  - **Face order.** If `MPoly.loopstart` is not monotonic, faces are reordered by it.
  - **UV selection.** Vertex and edge select flags on UVs are dropped for files older than
    5.0. Face select goes to `.uv_select_face` only for the active UV map.
  - **Renamed layers.** `CD_PAINT_MASK` → `.sculpt_mask`. `CD_CUSTOMLOOPNORMAL` →
    `custom_normal` (int16x2, emitted raw with `encoding: "loop_space_int16x2"`). The seam
    flag → `uv_seam` (no leading dot).
  - **Face sets.** A negative value meant "hidden" before 3.4: emit `abs()`, and fold the
    sign into `.hide_poly`.
  - **Vertex group names.**
    - For files before 3.0.11, names come from `Object.defbase`.
    - When several objects share a mesh, take the longest list. Blender does the same.
  - **Duplicate attribute names across domains.**
    - Blender 5.3 silently drops one of the two (for example `TestChar` with a point "Color"
      and a corner "Color").
    - **blendex keeps both, and renames the extra one with a suffix that marks the
      problem.** Decided by the user, 2026-12-02.
    - The attribute Blender keeps keeps its name. Each one Blender would drop becomes
      `<name>__DUPLICATE_<domain>`, for example `Color__DUPLICATE_point`.
    - The exported attribute also gets `"duplicate_of": "<name>"`, and the mesh's
      `warnings` list records the rename.
    - Which one Blender keeps is checked against the oracle: in `TestChar` the corner layer
      survives, and in `RetopoTest` the face layer. The rule goes in `rules/`, with both
      files as tests.
    - If the suffixed name is itself taken, append `_2`, `_3` and so on.
    - Attribute names stay unique per mesh. The oracle test compares the attributes Blender
      keeps directly, and checks that each suffixed attribute matches the raw layer.
- **Layers we don't understand** are never dropped silently. They go in `unsupported` with
  source, type, struct name, domain and count. MVP examples are `MDisps` with
  GridPaintMask, skin, and unknown CD types.

## Normalized mesh model (MVP; full spec goes in `docs/data-model.md`)

```
Mesh {
  name, library?                       // library path if linked
  counts: { points, edges, faces, corners }
  topology: {
    edge_verts:   int32x2[edges]
    face_offsets: int32[faces+1]       // face i = corners [off[i], off[i+1])
    corner_verts: int32[corners]
    corner_edges: int32[corners]
  }
  attributes: [ { name, domain: point|edge|face|corner,     // name unique per mesh
                  type: bool|int8|int32|int32x2|int16x2|float|float2|float3|float4|
                        color_float|color_byte|quaternion|float4x4|string,
                  internal: bool,      // Blender-hidden names starting with "."
                  encoding?: string,   // e.g. custom_normal
                  duplicate_of?: string, // set when renamed by the duplicate-name rule
                  data } ]
  uv_maps:          { names[], active, render }
  color_attributes: { names[], active, default }
  vertex_groups:    { names[], active,
                      weights: { offsets: int32[points+1], group: int32[], weight: float[] } }
  shape_keys:       [ { name, relative_to, value, slider_min, slider_max,
                        vertex_group, positions: float3[points] } ]  // first is the basis
  materials:        [ name | null ]
  unsupported:      [ { source, type, struct, domain, count } ]
  warnings:         [ { code, message } ]   // e.g. duplicate_attribute_name
}
```

- Attribute names follow current (5.3) Blender, so a 2.80 file and a 5.3 file export to the
  same thing. The one exception is the `__DUPLICATE_<domain>` suffix described above.
- Topology is kept apart from the attribute list, even though from 4.0 on it is stored as
  attributes.

## Text output format (shared by query and exporters)

**Proposal: strict JSON** (pretty by default, `--compact` for one line), with three
conventions.

- **Why JSON and not s-expressions or YAML:**
  - LLMs read and write JSON more reliably than anything else.
  - Every language can parse it.
  - The token savings of s-expressions are small, because numbers dominate the payload.
  - YAML's implicit typing (`no`, `1e3`, indentation) causes misreads.
- **Convention 1: bulk arrays are typed and elided.**
  - `{"$t":"float3","n":12000,"data":[...]}`.
  - Above `--max-items` (default 64), `data` holds the first and last few elements, plus
    `"elided":true` and `"stats":{"min":..,"max":..}`.
  - `--full` disables elision.
- **Convention 2: references are explicit.**
  - An ID is `{"$ref":"ME:Cube"}`.
  - A DATA block is `{"$ref":"ME:Cube/0x1a2b"}`.
  - A null pointer is `null`.
  - An unresolved pointer is `{"$dangling":"0x…"}`.
  - A linked ID is `{"$ref":"OB:Rig","library":"//rig.blend"}`.
- **Convention 3: `$`-prefixed keys are metadata,** never DNA member names. `$type` is the
  DNA struct name, and `$id` is the ID code and name.
- **Floats** use `std::to_chars` shortest round-trip.
- **Exporter output.**
  - `--format json`: everything inline.
  - `--format json+bin`: a glTF-style manifest plus a little-endian binary sidecar.

## Query language

The goal is something an LLM can write correctly the first time after one example.

```
query     := source step* ('|' func)*
source    := idtype ( '[' selector ']' )?        // mesh, object, ... or a 2-letter code (ME, OB)
           | '$file' | '$blocks' | '$dna' ( '.' StructName )? | '$libraries'
step      := '.' member                          // pointers auto-deref; ListBase auto-iterates
           | '[' selector ']'
selector  := INT | INT ':' INT | '*' | STRING      // STRING = ID name without the 2-char prefix
           | 'lib' ':' STRING ':' STRING           // linked ID: library path, name
           | predicate
predicate := disj ;  disj := conj ('or' conj)* ;  conj := atom ('and' atom)*
atom      := 'not' atom | '(' predicate ')' | path cmp literal     // cmp: == != < <= > >= ~
func      := count | keys | first | len | raw | schema | as(StructName) | export(mesh)
```

- `"Cube"` selects a **local** ID only. Linked IDs need the `lib:` form, or `[name == "Cube"]`
  to match both local and linked.
- **`void*` and raw pointers:** the target's type comes from the block's `SDNAnr` when the
  block is typed. A raw block is shown as bytes unless `| as(StructName)` is given. CD layer
  data is typed automatically from the CD type table.
- Steps map over arrays, like jq's implicit iteration. `--depth` (default 2) limits how far
  results are materialized.
- An unknown member is an error. The error lists the struct's actual members.

Examples:
- `mesh | count`
- `object["Cube"].data.totvert`
- `object[type == 1 and not (name ~ "WGT")].modifiers[*].name`
- `mesh["Body"].vdata.layers[*].name`
- `$dna.Mesh`
- `mesh["Body"] | export(mesh)`

## CLI

```
blendex info    FILE                          header, version.subversion, compression, ID counts, libraries
blendex query   FILE EXPR [--depth N] [--full] [--compact] [--max-items N]
blendex export  mesh FILE [NAME...] [-o out.json] [--format json|json+bin]
blendex dna     FILE [STRUCT]                 same as: query FILE '$dna.STRUCT'
```

- Exit codes: 0 ok, 1 usage, 2 file or format error, 3 query error.
- Errors are reported as JSON on stderr.

## wasm / TypeScript

- **Input without a double copy.**
  - JS calls `allocInput(size)`, receives a `Uint8Array` view onto wasm memory, and fills
    it.
  - It then calls `BlendFile.openInput(handle)`. Compressed input is inflated into a second
    buffer, and the input is freed.
  - If litestl can't return a live view of wasm memory, add that upstream rather than
    accept the element-by-element copy.
  - **Limit:** roughly 1 GB total, so about a 400 MB compressed file plus its inflated
    data. This goes in the docs.
- **API.**
  - `BlendFile.query(expr, options) → string` (JSON).
  - `exportMesh(name) → {manifest: string, buffer: Uint8Array}`.
  - `info() → string`.
- **Libraries** (only if milestone 9 is done) come through a JS `LibraryResolver` (foreign
  dispatch, synchronous). As built (milestone 11): JS provides library files ahead of
  time, through `loadLibraries`, and asks again for any that those need.
- **Threads.** No threads anywhere in code that is built for wasm.

## Build

- **Presets** (RelWithDebInfo only):
  - `windows` (VS clang-cl + Ninja)
  - `linux` (clang)
  - `wasm` (litestl `wasm-clang.cmake`)
  - All output goes to `build/<preset>`.
- **Environment:** `node extern/litestl/configureEnv.mjs cmake --preset windows`, because
  cmake and clang aren't on PATH outside vcvars. `--fetch-deps` provides the wasi sysroot.
- **Dependencies:** zstd (decompression sources, `ZSTD_DISABLE_ASM`) and miniz (`tinfl`
  only) are vendored with their licenses.
- **Language:** C++20, set explicitly. No exceptions.
- **Formatting:** `.clang-format` from litestl. A `format` target runs clang-format over
  `src/` and `tests/`.

## Testing

- **Unit tests** (ctest, litestl's header-only `tests/test_util.h`):
  - header and BHead variants
  - SDNA parsing on synthetic blocks
  - all ten member-name shapes
  - big-endian `EndianReader`
  - raw-block typing
  - scoped pointer resolution, including duplicates and dangling pointers
  - the CD type table
  - query lexer, parser and evaluator
  - the JSON writer
- **Corpus smoke test:** every file under `BLENDEX_CORPUS` (default
  `C:/blender/characters`, skipped if absent) must pass `info`, `query 'mesh[*].name'` and
  `export mesh` with no errors.
- **Oracle test.**
  - `tests/oracle/dump_mesh.py` runs in the installed Blender 5.3.
    - It **links** each mesh with `bpy.data.libraries.load(path, link=True)` rather than
      opening the file, because files saved in edit mode (for example `pipe fox` Cube.006)
      otherwise show empty attributes.
    - It writes each mesh in the normalized model.
  - We compare our export of the original file field by field. Counts and topology must
    match exactly; attributes must match by `(name, domain, type)` with byte-exact data.
  - Known, intended differences: attributes renamed with the `__DUPLICATE_` suffix are
    absent from the oracle, so they are checked against the raw layer instead.
  - **MVP gate:** the 10 oldest files.
  - **Coverage set** (required before claiming mesh-export completeness): `Nami Test`,
    `HeadSKeyViewPointToonTest`, `JeffPoses1` (shape keys), `VcolCharTest` and `TestChar`
    (MLoopCol, point colors), `AnimeGirl2` (generic props, face sets), `RetopoTest` and
    `DragonPrincess` (non-mainline CD types), `Jeff` (4.2), `MaleChar1` and
    `FanRemoteHolder` (5.x AttributeStorage).
  - Oracle outputs go to `build/oracle/` and are never committed, because they derive from
    the user's private files.
- **TypeScript:** node tests load the wasm, open a corpus file from bytes, query it, and
  export a mesh.

## Milestones

1. **Scaffold.**
   - Repo layout, litestl submodule, vendored zstd and miniz, presets, harness, `format`
     target, `.gitignore`, doc stubs.
2. **Container layer.**
   - `fileio`, `format`, `blendex info`, `blendex dna`. All 102 corpus files must open.
   - litestl PRs: 64-bit integer hash, `ValueOrError` fix, `path.h` inline functions and
     Windows separators.
3. **Views and output.** Scoped pointer maps, raw blocks, `StructView`, ListBase iteration,
   alias table, CD type table, `Value`, JSON writer.
4. **Query (MVP part 1).** `blendex query` and `docs/query.md`.
5. **Mesh export (MVP part 2).**
   - Adapters and rules.
   - `docs/data-model.md` and `docs/output-format.md`.
   - Oracle green on the 10 oldest files; smoke test green on all 102.
6. **Coverage.** Oracle green on the coverage set (shape keys, colors, face sets, 4.x, 5.x).
7. **wasm + TypeScript.**
   - `allocInput` path (plus a litestl PR if needed), bindings, a copied or upstreamed
     `gen_ts`, node tests.
8. **Objects and armatures.** Objects (transforms, world matrices, hierarchy, modifiers,
   constraints, pose), collections, scenes, armatures and bone collections
   (`docs/plans/m8-objects-armatures.md`).
9. **Materials.** Settings, shader node trees and node groups as Blender 5.3 loads them
   (`docs/plans/m9-materials.md`).
10. **Mesh extras.** MFace conversion (pre-2.63 files), custom-normal decoding, `MDisps`.
11. **Following linked libraries** (`docs/plans/m11-libraries.md`): queries follow linked
    IDs, `$libraries` and `$linked`, `--linked` exports, library files from JavaScript.
12. **Optional, not requested.** Seek-table random access and mmap.

## Progress

- **Milestone 1 (scaffold): done, 2026-12-02.** Deviations from the plan:
  - **`fileio` compression was pulled forward from milestone 2.** It is the cheapest way to
    prove the vendored zstd and miniz build and link on both the windows and wasm presets.
    It is tested on synthetic vectors and on the corpus's gzip file and both zstd files.
  - **`ByteBuffer` replaces `util::Vector<uint8_t>` for whole files.** `Vector` grows
    capacity to about 1.5× the request (`ensure_size`) and has an `int` size. A possible
    litestl PR would add exact-capacity allocation.
  - **The litestl submodule URL is `github.com/joeedh/litestl`.** The local checkout's
    `circuitly` remote is an old fork.
  - **`src/base/`** (Status, Result, ByteBuffer) is a directory the architecture list did
    not have.

- **Milestone 2 (container layer): done, 2026-12-02.**
  - What landed:
    - `blendex info` and `blendex dna`.
    - All 102 corpus files open with no errors (`test_corpus_open`, about 1.3 s for all).
    - On the 10 MVP files, block and ID counts match an independent Python scan.
    - Synthetic files (both byte orders, both pointer sizes, both header styles) are built
      by `tests/support/blend_builder.h`.
  - Found along the way:
    - Screens are written with the legacy block code `SN` but named `SR…`.
    - Placeholder IDs are typed by their name prefix. `BlendFile::id_code()` handles both
      cases.
  - Deviations:
    - Struct layouts are computed eagerly when the SDNA is parsed (about 1k structs, well
      under a millisecond), not lazily per struct.
    - The JSON writer was pulled forward from milestone 3, because `info` and `dna` need it.
    - The litestl PRs are deferred until something needs them. Nothing in milestone 2 did:
      struct lookup hashes names with our own FNV-1a into `Map<uint64_t, int>`, and
      `path.h` is unused. The 64-bit hash fix becomes relevant with the pointer maps in
      milestone 3.

- **Milestone 3 (views and output): done, 2026-12-02.**
  - What landed:
    - Pointer resolution (`BlendFile::resolve`), `StructView`/`FieldView`, `Target`,
      `ListIter`, the alias table (generated by `tools/gen_dna_aliases.py`) and the CD type
      table (`src/format/cd_types.cc`).
    - `Materializer` writes views as JSON. The conventions are in `docs/output-format.md`.
    - Synthetic tests in all five layouts (`test_views`).
    - A corpus test writes every ID of all 102 files at depth 2 (374 MB of JSON in about
      4 s) with no out-of-bounds read. All 101 dumps parse as JSON (two corpus files share
      a file name).
    - Every CustomData layer in the corpus resolves to a known type, except type 52 in
      DragonPrincess and FemaleCharTest1. That number comes from the non-mainline 3.3
      build and is reported as `"$cd_type": null`.
  - Deviations:
    - **No `Value` tree.** The `Materializer` writes views straight to the `JsonWriter`.
      Query results in milestone 4 will be lists of views (and scalars from functions), so
      a separate tree would only copy data. If a query function needs computed
      structure, it can write JSON directly.
    - **A sorted address index replaces the per-owner hash maps.** Each addressable block
      is stored as `(owner, address, block)`, sorted once at open and binary-searched. This
      is simpler, needs no lazily built state, keeps first-duplicate-wins through a stable
      tie-break, and avoids litestl's 32-bit integer hash. The litestl hash PR is no longer
      needed for this.
    - **Elision names the omitted range:** `"elided": {"start", "end"}`, not `true`. An
      LLM can then tell where the gap in `data` is.
    - **ID pointers are never expanded inline**, whatever the depth. A query follows them
      explicitly.
    - **`char *` pointers into raw blocks print as strings** at any depth (5.x attribute
      names are stored like this).
    - **Raw blocks are those with SDNA index 0.** In 5.x that index is `raw_data`; older
      files have `Link` there, and Blender used index 0 for raw writes in every era.

- **Milestone 4 (query): done, 2026-12-02.**
  - The detailed semantics, and the pressure test that reshaped them, are in
    `docs/plans/m4-query.md`. The user guide is `docs/query.md`.
  - Tested by `test_query` (exact outputs and error messages on a synthetic file, in two
    layouts) and `test_corpus_query` (15 queries on each of the 102 files).
  - Deviations from the grammar above:
    - Struct names and `SN` are accepted as sources. `$libraries` stays reserved for
      milestone 9.
    - Added hex literals, `contains`, `[INT]` in predicate paths, the `values` function,
      and `--query-file`.
    - Results are a stream of views, with no value tree (see milestone 3).
  - Known gap: 5.x `AttributeArray.data` prints as bytes until milestone 5 types
    attributes from `Attribute.data_type`.

- **Milestone 5 (mesh export, MVP): done, 2026-12-02.**
  - The detailed plan, its pressure test and the final rules are in
    `docs/plans/m5-mesh-export.md`. The user documentation is `docs/data-model.md`.
  - **Oracle:** all 10 MVP files match Blender 5.3 exactly (278 meshes).
    - So do all 100 corpus files that Blender 5.3 can load (6,576 meshes).
    - They cover 2.80 to 5.3, shape keys, colors, skin, and 4.x and 5.x storage.
    - Run `python tests/oracle/run.py`.
  - **Tests:** `test_export_mesh` (synthetic legacy mesh in two layouts, plus the rules)
    and `test_corpus_export` (invariants for every mesh of all 102 files).
  - **Deviations from the plan above:**
    - Library overrides are listed, not exported.
    - The oracle writes float32 bit patterns.
    - DragonPrincess and FemaleCharTest1 are out of the oracle set, because Blender 5.3
      cannot load them.
    - Face maps, shape key `mute`/`interpolation` and MFace-only meshes wait for
      milestone 6.

- **Milestone 6 (coverage): done, 2026-12-02.**
  - The gate (oracle green on the coverage set) was already met at the end of milestone
    5. This milestone closed the gaps that milestone 5 deferred. The record is in
    `docs/plans/m6-coverage.md`.
  - **Shape keys:** `relative`, `eval_time`, and per key `frame`, `mute` and
    `interpolation`. `shape_keys` is now an object, or `null`.
  - **Face maps:** converted the way Blender 5.3 does it, including its rename rules.
    No corpus file has face maps, so this was checked on patched copies of corpus
    files, which all match (`tests/oracle/face_maps/run.py`).
  - **Fix:** generic layers left in CustomData by 5.1+ files are ignored, as Blender does.
  - MFace-only meshes stay in milestone 8.
- **Milestone 7 (wasm + TypeScript): done, 2026-12-02.** The record is in
  `docs/plans/m7-wasm.md`; the API is described in `docs/typescript.md`.
  - **Deviation:** output streams to JS through litestl foreign dispatch instead of
    returning strings. The pressure test showed whole-document strings run out of wasm
    memory on large files.
  - **Buffer mode** (`--buffer`, and the API's default for parsed exports) writes bulk
    arrays as binary.
  - **litestl PRs, both merged:**
    - #24: `alloc::alloc` aborts when memory runs out, and `tryAlloc` returns null.
    - #25: the TS runtime keeps one descriptor cache per wasm module, so a module loaded
      again after a trap works.
  - **The CLI's stdout is binary on Windows**, so its output ends lines in LF, as the
    API's does.
- **Milestone 8 (objects and armatures): done, 2026-12-02.** The record is in
  `docs/plans/m8-objects-armatures.md`; the model in `docs/data-model-scene.md`.
  - **Renumbering:** the old milestone 8 was split. Materials are milestone 9, mesh extras
    10, and the old optional milestone 9 is now 11. Earlier entries still say "milestone
    9" for library following; that is milestone 11 now.
  - **Oracle:** 91 of 91 corpus files match Blender 5.3 (9 proxy files and 2 that crash
    Blender are skipped).
  - **Fixes on the way:** `ListIter` on lists of subclassed items (`docs/debugging.md`).
  - **litestl PR #26, merged:** stale wasm views while reading the binding info.
- **Milestone 9 (materials): done, 2026-12-02.** The record is in
  `docs/plans/m9-materials.md`; the model in `docs/data-model-material.md`.
  - **Oracle:** 100 of 100 corpus files match Blender 5.3 (2 that crash Blender are
    skipped).
  - **Approach:** a socket-declaration table generated from Blender 5.3
    (`tools/gen_shader_nodes.py`), the socket sync, and about 30 load-time rules run in
    Blender's order. Old changes that no corpus file needs get a `not_migrated` warning.
  - **Fix on the way:** `StructView::field` crashed on an invalid view.
- **Milestone 10 (mesh extras): done, 2026-12-02.** The record is in
  `docs/plans/m10-mesh-extras.md`; the model in `docs/data-model.md`.
  - **MFace meshes** (before 2.63) convert as Blender 5.3 does. With them, the mesh
    oracle matches all 109 little-endian pre-2.80 Blender test files (76 before).
  - **`corner_normals`:** for meshes with custom normals, or for every mesh with
    `--normals`. All 100 corpus files match Blender 5.3 with `--normals`.
  - **`multires`:** grids, hidden flags and paint masks. The multires oracle matches in
    all 26 files with MDisps (MultiresBugTests' Simple multires is expected to differ and
    gets a `not_migrated` warning).
  - **Fixes on the way:** big-endian files listed no IDs; `read_column` truncated `U32`
    values in byte-swapped files; old files now get crease and bevel weights when their
    `cd_flag` is unset.
- **Milestone 11 (linked libraries): done, 2026-12-03.** The record is in
  `docs/plans/m11-libraries.md`; the behaviour in `docs/libraries.md`.
  - **Queries** follow linked IDs into their library files, by default (`--no-libraries`
    turns it off). New sources: `$libraries` and `$linked`. Placeholders that cannot be
    followed get `$unresolved`.
  - **Exports:** `--linked` adds every ID of the document's kinds that Blender would load,
    exported from its library file, plus a `libraries` list.
  - **TypeScript:** `loadLibraries`, `libraryRequests`, `provideLibrary`, and `linked` in
    the export options.
  - **Oracle:** on all 16 corpus files that link libraries, blendex's linked IDs are the
    ones Blender 5.3 loads, and every linked entry equals its library's direct export.

## Decisions (user, 2026-12-02)

- **"Delayed parsing of library blocks"** means Blender data blocks (IDs and their DATA),
  not linked `.blend` libraries. Lazy data-block decoding is core. Following linked
  libraries became optional (milestone 9).
- **The 10 oldest files** are ranked by header version, with ties broken by modification
  time. That gives the list in `CLAUDE.md`.
- **Duplicate attribute names:** keep the attribute, renamed with the
  `__DUPLICATE_<domain>` suffix, plus `duplicate_of` and a warning.
- **The binary name** is `blendex`.

## Pressure test (round 1, 2026-12-02)

A fresh subagent was given the plan and the code, but not the reasoning. It wrote a
Python BHead/SDNA parser and a Blender 5.3 oracle, and checked all 102 corpus files. A direct
reader built to the plan's model matched Blender byte for byte on the MVP meshes.

**Survived:**
- Both header kinds and the three BHead layouts.
- zstd as independent frames plus a seek table, readable by a streaming decoder.
- `DNA1` at the end.
- No struct padding (102/102 files).
- The member-name grammar, with one more shape found: `*x[N][N][N]`.
- DATA ownership by the preceding ID.
- `LI` followed by its placeholders.
- ID `old` values unique.
- 5.x DATA ids scoped per ID.
- The 3.0.11 vertex-group cutoff.
- The oracle approach in general.
- litestl's SBO containers, `Uint8Array` returns, foreign dispatch, the wasm toolchain, and
  `configureEnv.mjs`.

**Broke, and how the plan changed:**
- **"Pre-5.0 DATA pointers are globally unique; use a global fallback map."** `Jeff.blend`
  reuses `old` values across IDs, and `DragonPrincess` duplicates them inside one ID.
  → Resolution is scoped to the owner only, first duplicate wins, misses become
  `$dangling`.
- **"Decode every block through SDNA."** Raw `SDNAnr=0` blocks are common (paint mask,
  bool layers, MDisps, `Mesh.mat`). → Added raw blocks typed by the referring field, and
  `as(Struct)` in queries.
- **"Version is consulted only for face sets and cd_flag."** CD type numbers are not in
  SDNA and have been reused (20, 22, 45, 46, 52), and non-mainline builds add more.
  → Added a versioned CD type table, cross-checked against struct names; mismatches go to
  `unsupported`.
- **"Versioning only relabels data."** It also applies creation conditions, null-data
  rules, face reordering and UV-select rules, and it drops duplicate names. → These are now
  listed as rules. Duplicates are kept under a suffixed name (a user decision).
- **"Files up to ~90 MB."** Files reach 209 MB, and wasm is capped at 1 GB with an
  element-by-element copy of arguments. → Added the `allocInput` zero-copy path and a
  documented limit.
- **"MFace-only meshes come from files older than 2.81.2."** They come from files older
  than 2.63. → Corrected; post-MVP.
- **Oracle with `blender -b FILE`.** It fails on files saved in edit mode. → The oracle
  links the meshes instead.
- **litestl gaps.**
  - Problems found: `ValueOrError` doesn't compile; errors carry no payload; the 64-bit
    hash drops the high bits; the include roots expose `io/` and `util/`; `gen_ts` is a
    fixture; `Vector<uint8_t>` arguments are typed `number[]`; the WASI shim can't read
    files and threads can't spawn.
  - Plan changes:
    - our own `Status`/`Result`
    - upstream PRs
    - renamed directories
    - copied `gen_ts`
    - `std::span<const uint8_t>` for input
    - no file I/O or threads in wasm
- **MVP files don't exercise shape keys, colors, face sets or bevel weights.** → Added an
  oracle coverage set and milestone 6.

**Not yet verified:** the `linux` preset (it has never been built), and the query
language's usability for LLMs. Since verified: the miniz gzip path
(`NormalMapExample.blend` is gzip, in every oracle run) and the `allocInput` zero-copy
view (milestone 7's TypeScript tests).
