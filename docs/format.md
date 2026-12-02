# The .blend file format, as blendex reads it

This covers the container layer: everything up to, but not including, decoding struct
contents. Facts were checked against Blender's source (`C:/dev/blender/main`, 5.3 alpha) and
against all 102 files of the test corpus (Blender 2.80–5.3).

Code: `src/fileio/` (bytes, compression), `src/format/` (header, blocks, SDNA),
`src/blend/blend_file.*` (the opened file).

## Compression

| First bytes | Meaning | Written by |
|---|---|---|
| `BLENDER` | uncompressed | all versions |
| `1f 8b 08` | gzip, one member | ≤ 2.93 |
| `28 b5 2f fd` (or a skippable frame `5? 2a 4d 18`) | zstd | ≥ 3.0 |

- **gzip.** blendex parses the gzip header itself, inflates with miniz `tinfl`, and checks
  the CRC-32 and the size field.
- **zstd.** Blender writes independent frames, each recording its content size, then a
  seek-table skippable frame (magic `0x184D2A5E`, footer magic `0x8F92EAB1`). Frames do not
  align with block boundaries. blendex sums the frame content sizes, allocates once, and
  decodes everything. Frames without a size fall back to a streaming decode.
- The whole file is inflated into memory. The compressed copy is freed straight away.

## Header

| Variant | Layout | Example |
|---|---|---|
| Legacy (12 bytes) | `BLENDER` + pointer size (`_`=4, `-`=8) + endianness (`v` little, `V` big) + 3 version digits | `BLENDER-v280` |
| New (17 bytes, 5.0+) | `BLENDER` + header size `17` + `-` + format version `01` + `v` + 4 version digits | `BLENDER17-01v0503` |

- The new header always means 8-byte pointers, little-endian, and `LargeBHead8`.
- The version is the Blender version × 100 (`280` = 2.80, `503` = 5.3).

## Blocks

Each block is a header (BHead) followed by `len` payload bytes holding `nr` structs of SDNA
type `SDNAnr`.

| BHead | When | Fields, in order | Size |
|---|---|---|---|
| `BHead4` | 4-byte pointers | `int code, len; uint32 old; int SDNAnr, nr` | 20 |
| `SmallBHead8` | 8-byte pointers, legacy header | `int code, len; uint64 old; int SDNAnr, nr` | 24 |
| `LargeBHead8` | new header | `int code, SDNAnr; uint64 old; int64 len, nr` | 32 |

- **Codes** are four bytes, compared as raw bytes and never byte-swapped:
  - `DATA`, `GLOB`, `DNA1`, `REND`, `TEST`, `USER`, `ENDB`;
  - ID blocks: two characters plus two zero bytes, for example `ME\0\0`.
- **Order** in every corpus file: `REND`, `TEST`, `GLOB`, then each local ID immediately
  followed by its DATA blocks, then the `LI` blocks with their placeholders, then `DNA1`,
  then `ENDB`. The schema comes last, so blendex indexes all block headers first.
- **Ownership:**
  - A DATA block belongs to the ID block that heads its run.
  - IDs that follow an `LI` block belong to that library.
  - In the corpus these are link placeholders: block code `ID`, holding only an `ID`
    struct. In 5.x files they can also be packed linked IDs.
- **`old`** is the address the block had when it was written; from 5.0 on it is a stable id.
  It is how pointers in struct data refer to blocks.
- **Raw blocks.** A DATA block with SDNA index 0 is untyped: a float array, a string, an
  array of pointers. In 5.x files struct 0 is the placeholder `raw_data`. In older files it
  is `Link`, and Blender wrote raw data with index 0 anyway. The pointer that leads to a
  raw block supplies its type (`float (*co)[3]`, `char *name`). CustomData layers are typed
  from the layer type table.

## Pointer resolution

- **DATA addresses are scoped to their owning ID.** The same address can appear under
  several IDs (Jeff.blend reuses addresses; 5.x stable ids repeat across IDs). A pointer
  inside an ID's data is looked up among that ID's DATA blocks first.
- **ID addresses are file-wide.** A pointer whose declared type is an ID struct
  (`Material *ma`) is looked up among ID blocks first.
- Whichever lookup comes first, the other is tried if it misses.
- **Duplicates:** within one scope, the first block with a given address wins.
- **Misses are normal.** Runtime pointers are written as they were in memory, and only
  block starts are addressable. A miss is reported as dangling, never as an error.
- **Implementation:** one array of `(owner, address, block)` sorted at open, searched by
  binary search (`BlendFile::resolve`).
- **Quirk: screens.** Screens are written with the legacy block code `SN`, but their ID
  names start with `SR`, the current code. `BlendFile::id_code()` returns the code from the
  name, which also gives placeholders their real type.

## GLOB

- The `GLOB` block holds a `FileGlobal` struct. blendex reads these fields through the
  schema: `subversion`, `minversion`, `minsubversion` and `build_hash`.
- Builds from outside the official release pipeline write `build_hash` as "unknown".

## SDNA (`DNA1`)

The tables, in file byte order, each section padded to a multiple of 4:

1. `SDNA`, `NAME`, int count, NUL-terminated member names
2. `TYPE`, int count, NUL-terminated type names
3. `TLEN`, one int16 size per type
4. `STRC`, int count, then per struct `{int16 type, int16 n, n × {int16 type, int16 name}}`

Notes:

- **Primitives** are recognised by type name, never by type index: the index order changed
  over Blender's history. `long` and `ulong` follow their TLEN size. `bool` and runtime-only
  types have size 0 and appear only behind pointers.
- **Member names** are C declarators. These shapes occur in the corpus:

  | Shape | Meaning | Size |
  |---|---|---|
  | `x`, `x[N]`, `x[N][M]`, `x[N][M][K]` | value or fixed array | type size × elements |
  | `*x`, `**x` | pointer | pointer size |
  | `*x[N]`, `*x[N][M]`, `*x[N][M][K]` | array of pointers | pointer size × elements |
  | `(*x)()` | function pointer | pointer size |
  | `(*x)[N]` | pointer to an array (the dims describe the pointee) | pointer size |

- **No padding.** Struct sizes equal the sum of their member sizes in all 102 corpus files,
  so member offsets are running sums. blendex counts any struct that breaks this and
  `blendex info` reports it as a warning.
- **Old names.** Files keep the old "static" names (`Mesh.totvert`, `Library.name`, the
  struct `Lamp`). `blendex dna` shows the schema exactly as stored. Lookups accept current
  names too (`format/aliases.h`); the table of pairs is generated from Blender's rename list
  by `tools/gen_dna_aliases.py`.

## Commands

- `blendex info FILE` reports compression, sizes, Blender version and subversion, header
  layout, block and SDNA counts, local IDs grouped by type, and linked libraries with their
  IDs. Name lists stop at `--max-items` (default 64).
- `blendex dna FILE` lists every struct with its size. `blendex dna FILE Mesh` shows one
  struct's members with their declarator, type, kind, offset, size and dims.
