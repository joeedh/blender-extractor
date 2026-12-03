# Output format

Every blendex command writes strict JSON to stdout: pretty-printed by default, on one line
with `--compact`. Lines end in LF on every platform, Windows included, and the TypeScript
API (`docs/typescript.md`) produces the same bytes. Errors go to stderr as `{"error": "<code>", "message": ..., "offset": ...}`,
where `offset` (a file position) is present only for format errors. This page
covers how file data is written. Code: `src/value/json_writer.*` (the writer) and
`src/value/materialize.*` (views to JSON).

## Values

| Data | JSON |
|---|---|
| Integer and float members | numbers; floats use the shortest text that round-trips, and negative zero is written `-0.0` so parsers keep its sign |
| NaN, ±infinity | the strings `"NaN"`, `"Infinity"`, `"-Infinity"` |
| `bool` members | `true` / `false` |
| `char name[N]` | a string, cut at the first NUL. Invalid UTF-8 becomes U+FFFD |
| `char names[M][N]` | an array of strings |
| `char *x` into a raw block | a string |
| Small fixed arrays (`float co[3]`, `float mat[4][4]`) | nested JSON arrays |
| A value of a type that is neither a struct nor a primitive | `{"$opaque": "<type name>"}` |
| A non-null function pointer | `{"$opaque": "function pointer"}` |

## Structs

```json
{"$type": "Mesh", "$id": "ME:Cube", "id": {...}, "totvert": 8, ...}
```

- `$type` is the struct name as stored in the file. Old files keep old names (`Lamp`).
- `$id` is present on ID structs: the 2-letter code and the name without its prefix.
- `$library` is present on IDs from a library: the library's display path
  (`//..\rig.blend`; see [libraries.md](libraries.md), "Labels"). That covers the
  placeholders of linked IDs and the IDs a query followed into a library file.
- `$unresolved` is present on a placeholder that could not be followed into its library:
  `"missing_library"`, `"missing_id"` or `"main_file"`.
- Members appear in file order, under their stored names (`totvert`, not `verts_num`).
  Queries accept either name.
- Keys starting with `$` are always metadata. No DNA member name starts with `$`.

## References

| Pointer | JSON |
|---|---|
| null | `null` |
| to an ID | `{"$ref": "ME:Cube"}` |
| to a linked ID | `{"$ref": "OB:Rig", "library": "//rig.blend"}` |
| to a DATA block, when not expanded | `{"$ref": "ME:Cube/0x1a2b"}`: the owning ID, then the block's stored address |
| to nothing in scope | `{"$dangling": "0x1a2b"}` |

- Pointers to IDs are **always** references, never expanded inline, so one ID never pulls
  in the whole file. Follow them with a query step instead.
- Dangling pointers are normal. Runtime-only pointers (caches, `runtime` structs) are
  written with whatever address they had in memory.
- Pointers to other DATA blocks are expanded while depth remains (see below).

## Arrays behind pointers

A pointer to more than one element becomes a typed envelope:

```json
{"$t": "float[3]", "n": 35804,
 "data": [[0.1, 0.2, 0.3], ..., [0.4, 0.5, 0.6]],
 "elided": {"start": 60, "end": 35800},
 "stats": {"min": [-1, -1, 0], "max": [1, 1, 2]}}
```

- `$t` is a struct name (`"MVert"`) or a primitive type with an optional component
  count: `float`, `double`, `int8`, `uint8`, `int16`, `uint16`, `int32`, `uint32`,
  `int64`, `uint64`, `char`, `bool`, and forms such as `float[3]` or `int16[2]`.
- `n` is the element count.
- When `n` exceeds `--max-items` (default 64), `data` keeps the first and last few
  elements. `elided` gives the omitted half-open index range: elements `start` to
  `end - 1` are missing. `--full` turns elision off.
- `stats` appears only on elided primitive arrays: per-component minimum and maximum over
  all `n` elements, NaNs skipped.
- A pointer to exactly one struct is written as that struct, not as an envelope.
- A `**x` member (an array of pointers) is a JSON array of references.
- A raw block whose type is unknown is `{"$t": "bytes", "n": <length>, "$ref": ...}`.
- Fixed array members longer than `--max-items` use the same envelope, with
  `"$t": "array"` for arrays of structs.

## ListBase

- A `ListBase` member is a JSON array of its items, in list order.
- Past `--max-items`, the array ends with `{"$elided": <count>}`.
- If the chain ends on an unresolvable pointer, the array ends with `{"$dangling": ...}`.
- When depth has run out, it is `{"$type": "ListBase", "n": <count>, "$elided": true}`.

## Depth

`--depth` (default 2) limits how many levels below the selected value are written. Each
nested struct, followed pointer and list costs one level. When depth runs out:

- A nested struct becomes `{"$type": "CustomData", "$elided": true}`.
- A pointer becomes a reference.

## CustomData layers

- A `CustomDataLayer` gets `"$cd_type"`: Blender's type name without `CD_`, such as
  `"PROP_FLOAT3"` or `"MLOOPUV"`, or `null` when the number is not known.
- Its `data` is written with the right element type even when the block is untyped.
- Layer type numbers are not part of the file's schema and have changed meaning over time.
  blendex resolves them from the number, the file's version and the data block's struct;
  see `src/format/cd_types.cc`.

## Buffer mode

`blendex export mesh --buffer PATH`, and exports with `buffers: true` in the TypeScript
API, take bulk arrays out of the JSON. Each array's bytes go to a separate binary stream
(the file PATH on the CLI), and the JSON holds a reference in place of `data`:

```json
{"$t": "float3", "n": 35804, "buffer": {"offset": 0, "bytes": 429648}}
```

- **Offsets** count from the start of the binary stream. Every array starts at a multiple
  of 16 bytes, and the padding bytes before it are zero, so any typed array can be made
  directly over the stream.
- **Element layout:** the model's own types (`docs/data-model.md`), little-endian, with no
  padding inside an array. `float3` is 12 bytes per element, `bool` one byte, and so on.
  Float values keep their exact bits, NaN payloads included.
- **Complete:** `--max-items` does not apply. Every array is written whole.
- **Total size:** the document ends with `"buffer": {"bytes": N}`, the stream's length.
- **Use it for large files:** for `Fox Five.blend` (178 MB), the JSON export is 259 MB.
  Buffer mode writes 14 KB of JSON plus a 140 MB stream, and a reader parses none of the
  values.
