# Milestone 7: wasm and the TypeScript API

## Goal

- **A TypeScript API** over the same code as the CLI, compiled to wasm and bound through
  litestl's binding system. It offers opening a file from bytes, `info`, `query` and
  `export mesh`.
- **Same output.** For the same file and options, the API produces the same bytes as the
  CLI. The node tests check this.
- **Exports without huge JSON.** A buffer mode puts bulk arrays in a binary stream that JS
  reads as typed arrays, instead of as JSON numbers.
- **Large files work.** No output document is ever held whole in wasm memory.

The design below is the version after the pressure test. The section at the end records
what the first version claimed, and what broke.

## What litestl gives, and what it doesn't

Checked by reading `extern/litestl/binding/` and by experiment (pressure test):

- **Strings:** `const util::string &` parameters and `util::string` returns cross as JS
  strings.
- **Bytes to JS:** a returned `Vector<uint8_t>`, or a `uint8` vector or span passed to a
  JS method (foreign dispatch), arrives as a `Uint8Array`, copied once with `slice`.
- **Bytes from JS:** span and vector parameters copy one element at a time (`writeScalar`
  in `buildArgs`), which is far too slow for a 200 MB file. Bulk input must not use them.
  - A vector of strings is refused outright.
- **`void *` returns** reach JS as a plain number in wasm32, which is enough for JS to make
  a view of wasm memory.
- **Foreign dispatch:** C++ can call a method of a JS object, synchronously, through
  `binding::foreign::call` (see `tests/bindings/fixture.cc`, `Probe`).
- **Free functions** can return an owned pointer to a bound struct (`returnsOwned`). JS
  can call its methods, and dispose frees it.
- **Structs with a constructor** have no generated class that `new` can call. JS
  constructs them with `backend.constructWith(type, ctorName, ...)`.
- **Memory:**
  - The module links with `--max-memory=1073741824`, and `instantiateWasi` defaults to at
    most 16,384 pages. Both are 1 GB.
  - Memory is a shared `WebAssembly.Memory`, so a browser page needs cross-origin
    isolation (COOP and COEP headers).
  - wasm memory never shrinks.
- **Allocation failure:** `alloc::alloc` returns null and litestl's containers don't check
  for it.
  - In wasm, address 0 is ordinary memory, so this silently corrupts the module.
  - In the experiment the module then hung.
- **Generator:** `binding::generators::generateTypescript`, run natively as in
  `tests/bindings/gen_ts.cc`. `tsc --strict` accepts its output.

## Design

### Output goes to a sink, never to a whole-document string

- **`JsonWriter` gains a chunk mode:** a callback that receives each full 1 MiB chunk and
  the last partial one. The `FILE *` mode becomes one user of it.
- **`ByteSink`** (`src/base/byte_sink.h`) is the interface both outputs go to:
  - `text(span)` receives JSON text;
  - `binary(span)` receives buffer-mode bytes;
  - `failed()` reports that the receiver gave up.
- **On the CLI:** text goes to stdout, and binary goes to the `--buffer FILE` of
  `export mesh`. The CLI also sets stdout to binary mode on Windows, so its output has
  `\n` line ends, like wasm's.
- **In wasm:** both go to a JS object through foreign dispatch, as a
  `std::span<const uint8_t>`.

### Shared document writers

The bodies of `run_info` and `run_export` move into `bx_core`:

- **`write_info(JsonWriter &, const BlendFile &, std::string_view file_label,
  int max_items)`** in `src/blend/info.{h,cc}`.
- **`mesh::write_export(JsonWriter &, const BlendFile &, std::string_view file_label,
  names, const JsonOptions &) -> Status`** in `src/export/mesh/document.{h,cc}`. The name
  lookup, override errors and `linked` list come with it.
- **`file_label`** is the path on the CLI, and the name JS passes in the API.
- **Error JSON:** `write_error(JsonWriter &, const Status &)` replaces the CLI's
  hand-written error printer, so the CLI and the API write errors the same way.

### Buffer mode

- **What `write_bulk` writes:** when `mesh::JsonOptions::buffer` is set, `write_bulk`
  sends the array's bytes to `ByteSink::binary`. In place of `data` it writes
  `{"$t": "float[3]", "n": 35804, "buffer": {"offset": 0, "bytes": 429648}}`.
- **Byte layout:**
  - The model's own element layout, little-endian.
  - Each array starts at a multiple of 16 bytes. Padding bytes are zero.
  - Float values keep their exact bits. Bools are one byte.
  - Offsets are counted in `uint64_t`.
- **`max_items` is ignored** in buffer mode: buffers are always complete.
- **Documentation:** `docs/output-format.md`.

### Safe allocation

- **litestl PR:** `alloc::alloc` aborts when `malloc` fails, so wasm traps cleanly instead
  of writing through a null pointer. `alloc::tryAlloc` returns null instead, for callers
  that handle failure.
- **`ByteBuffer`** uses `tryAlloc`. On failure its size is 0 and `ok()` is false. Every
  caller checks this and returns an `Io` or `Format` error.
- **Sizes computed from counts in the file** (`totvert * 12` and the like) are multiplied
  in 64 bits and checked before allocating. On wasm32, `size_t` is 32 bits, so an
  unchecked product can wrap to a small buffer that the data then overruns.

### The bound API (`src/bind/`)

Bound under the namespace `blendex`, so the generated TS lands in `blendex/`:

- **`blendex::InputBuffer`**:
  - **Constructor** `(uint32 size)`.
  - **`data()`** returns a `void *`, which is 0 if allocation failed.
  - **`size()`** returns the size.
- **`blendex::Output`** is an interface (`isInterface`) that JS implements:
  `text(span)` and `binary(span)`.
- **`blendex::open(InputBuffer &input, const string &name) -> Blend *`**, owned by the
  caller:
  - It moves the bytes out of `input`, inflates them if they are gzip or zstd, and
    indexes the file.
  - An uncompressed file is never copied inside wasm.
  - It returns null on failure.
- **`blendex::lastError() -> string`**: the last failure as error JSON, or empty.
- **`blendex::Blend` methods.** Each takes an `Output` handle, writes its document there
  and returns `bool`:
  - `info(out, pretty, maxItems)`;
  - `query(out, expr, depth, maxItems, full, pretty)`;
  - `exportMesh(out, names, maxItems, pretty, buffers)`, where `names` holds the mesh
    names separated by NUL characters, and is empty for every mesh.
- **Module entry:** `src/bind/wasm_entry.cc` exports `BX_GetManager`. The module is
  `build/wasm/src/bind/blendex.wasm`.
- **Generator:** `blendex_gen_ts` (native, `src/bind/gen_ts.cc`) writes the generated TS
  to a directory given on its command line.

### TypeScript (`ts/`)

- **`ts/src/index.ts`** is a thin convenience module over the generated classes. It
  does no marshalling of its own.
  - **`loadBlendex(wasmBytes)`** instantiates the module and sets the backend.
  - **`openBlend(bytes, name?)`** copies the bytes into an `InputBuffer` with one
    `set`, through a view of `wasmMemory.buffer` made after allocating, and opens it.
  - **`allocInput(size)`** returns `{view, open(name?)}`, so a caller can read a file
    straight into wasm memory.
    - The view must not be used after `open`: it then aliases the file's bytes.
  - **`BlendFile` methods:**
    - `info(opts)` and `query(expr, opts)` return a string, decoded from the streamed
      chunks.
    - `exportMeshes(names?, opts)` returns the parsed document. With `{buffers: true}`,
      each `buffer` reference is replaced by a typed array over the received bytes.
    - Each also takes `{onText, onBinary}`, which passes the chunks through unbuffered.
  - **Errors:** a failure throws a `BlendexError` (code, message, offset).
    - A wasm trap (out of memory, for instance) throws a `BlendexError` with code
      `trap`.
    - After a trap the module is unusable and must be loaded again.
- **Packaging:** `ts/package.json` pins the same dev dependencies as litestl's binding
  tests (typescript, esbuild-wasm, @types/node), and has a lockfile. `npm ci` fetches
  them.
- **`ts/run.mjs`** runs four steps:
  1. `blendex_gen_ts`;
  2. `tsc --noEmit` over the generated code, the runtime and the API;
  3. an esbuild bundle of the tests;
  4. `node --test`.

### Tests

- **Without the corpus:**
  - bytes that are not a .blend file throw a `format` error;
  - a bad query throws a `query` error;
  - an unknown mesh name throws a `query` error;
  - an `Output` that throws makes the call fail with that message.
- **With the corpus** (skipped if absent), for the 10 MVP files plus a zstd file:
  - `info`, a fixed query and the export (JSON mode, compact and pretty) equal
    `blendex.exe` output byte for byte;
  - buffer mode's manifest and bytes equal `blendex export mesh --buffer`;
  - the `linked` section is included.
- **Large files:** `Fox Five.blend` (178 MB) exports in both modes without running out of
  memory.
- **Native:** `test_export_mesh` covers buffer mode (offsets, alignment, bytes) and the
  64-bit size checks.
- **ctest:** `ts_api` runs `ts/run.mjs` from the windows preset when `ts/node_modules`
  exists.
  - The wasm module's path is the cache variable `BLENDEX_WASM_MODULE`, as litestl does
    with `LITESTL_CONFORMANCE_WASM`.
  - The test skips (exit 77) when the module has not been built.
  - It carries the label `wasm`.

### Limits, for `docs/typescript.md`

- **Memory is at most 1 GB, and never shrinks.**
  - Opening needs the stored size plus the inflated size for compressed files, or the
    file size for uncompressed ones.
  - An export holds one mesh's model at a time.
- **No threads and no file system:** every byte arrives from JS.
- **Browsers** need cross-origin isolation for shared memory.
- **Module size:** RelWithDebInfo leaves about 8.5 MB of DWARF in the 9.7 MB module.
  Stripping it is a packaging step, not part of this milestone.

## Out of scope

- Following linked libraries from JS (milestone 9 at the time; done in milestone 11).
- An N-API build, and a build without threads (for pages that aren't cross-origin
  isolated).
- A litestl fast path for span input. Not needed, since bulk input avoids spans.

## Pressure test (2026-12-02)

A fresh subagent built a scratch wasm module (bx_core plus a draft of the bindings). It
ran that module against `blendex.exe` on corpus files.

### Survived

- **Returns to JS:**
  - `void *` returns arrive as numbers.
  - Owned returns from free functions work, and dispose frees them (litestl's memory
    count returns to its baseline).
  - A null return arrives as `undefined`.
- **The input path:**
  - A `uint32` constructor argument works.
  - Moving the bytes from `InputBuffer` into the file works for raw, gzip and zstd input.
- **Large values:** 120 MB string and byte returns arrive intact, and TextDecoder never
  sees shared memory.
- **Heap views:**
  - The runtime refreshes its heap views after memory grows.
  - A caller's view of `wasmMemory.buffer` stays valid.
- **Memory limits:** both 1 GB limits are as stated.
- **Generator:** no name collisions, and `tsc --strict` passes.
- **Same output:** query and export output are byte-identical between wasm and native for
  the 10 MVP files and a zstd file, once line ends are normalized.
- **Robustness and speed:**
  - Nothing aborts.
  - Opening a 178 MB file takes 62 ms.

### Broke, and how the plan changed

1. **Whole-document strings run out of memory.**
   - Exporting `Fox Five.blend` builds 259 MB of JSON, which needs well over 1 GB in the
     writer, then its string copy.
   - The failed allocation then hung the module.
   - **Changed:**
     - Output streams to JS in chunks.
     - `alloc` aborts on failure (litestl PR).
     - `ByteBuffer` checks its allocation.
     - A large-file test was added.
2. **Line ends:** the CLI wrote `\r\n` on Windows, so "byte for byte" failed. Now the
   CLI's stdout is in binary mode.
3. **`ByteBuffer` lied on failure:** it kept its size while its data was null. Now it
   checks, and so does `InputBuffer`.
4. **Several mesh names could not be passed,** because a vector of strings is refused.
   Now the names are NUL-separated.
5. **Browsers need cross-origin isolation** for shared memory. Now documented.

### Also from the review

- **Counts from the file can wrap `size_t` on wasm32.** Sizes are now checked in 64 bits.
- **Untested parts:** `linked`, `info` and pretty export are now tested.
- **ctest wiring** uses a cache variable for the wasm module.
- **`lastError`** reuses a shared error writer.
- **`info`** takes `maxItems`.

## Result

- **The API matches the CLI byte for byte** for the 10 MVP files and the zstd file
  `FanRemoteHolder.blend` (`ts/test/api.test.ts`). Checked:
  - `info`, at the default and with `--max-items 3`;
  - two queries;
  - the export in JSON mode (compact and pretty, all meshes and named ones);
  - the export in buffer mode (manifest and bytes).
- **Large files work.** `Fox Five.blend` (178 MB) exports in both modes. Its 259 MB JSON
  export streams through, and its hash matches the CLI's. Before the redesign, the same
  export hung the module.
- **Errors:** format, query, unknown-mesh, sink and allocation errors each throw a
  `BlendexError` with the CLI's code, and the module keeps working afterwards.
- **Native tests:** `test_export_mesh` covers buffer mode (offsets, padding, bytes) and the
  count check. A corrupt `totvert` gives a `bad_count` warning and an empty mesh.
- **ctest `ts_api`** runs the whole TypeScript suite (22 tests).
- **Found while testing:** a second module loaded in the same process (as after a trap)
  used the first module's memory. litestl's runtime cached type descriptors by address
  across all modules. Fixed upstream in litestl PR #25, and a test simulates a trap,
  then checks that a separate module still works.
- **litestl PRs #24 (allocation) and #25 (runtime cache)** are merged. The submodule
  points at litestl master.
- **Not tested:** a real out-of-memory abort, since no corpus file exhausts memory any
  more. The path after a trap is tested with a simulated one: a `RuntimeError` thrown
  inside a foreign call.
