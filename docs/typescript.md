# TypeScript API

blendex compiled to wasm, for node and browsers. It reads a .blend file from bytes and
gives the same output as the CLI: `info`, `query` and `export mesh`, as JSON text, with
the same bytes. The design record is `docs/plans/m7-wasm.md`.

## Building

- **The module:** the `wasm` preset builds `build/wasm/src/bind/blendex.wasm` (see
  CLAUDE.md).
- **The bindings' TypeScript** is generated, not written by hand.
  `build/windows/src/blendex_gen_ts.exe OUTDIR` writes it. `ts/run.mjs` writes it to
  `ts/generated/`, which is not committed.
- **The API** is `ts/src/index.ts`, a thin layer over the generated classes and
  litestl's runtime (`extern/litestl/binding/typescriptRuntime`). It imports them as
  `blendex-generated/*` and `@litestl/typescript-runtime`; `ts/tsconfig.json` and the
  esbuild aliases in `ts/run.mjs` map both.
- **Tests:** run `npm ci` in `ts/` once, then `node ts/run.mjs` (or ctest's `ts_api`).

## Use

```ts
import {readFileSync} from 'node:fs'
import {loadBlendex} from './ts/src/index'

const bx = await loadBlendex(readFileSync('build/wasm/src/bind/blendex.wasm'))
using file = bx.open(readFileSync('Worm.blend'), 'Worm.blend')

file.info()                              // the `blendex info` document, as text
file.query('mesh[*].name')               // a query result, as text (docs/query.md)
file.exportText(['Body'])                // `blendex export mesh FILE Body`, as text
const doc = file.exportMeshes()          // parsed, with typed arrays (buffer mode)
doc.meshes[0].topology.corner_verts.data // an Int32Array
file.exportObjects()                     // `blendex export object`, parsed
file.exportText([], {kind: 'armature'})  // `blendex export armature`, as text
file.exportMaterials(['Skin'])           // `blendex export material`, parsed
await file.loadLibraries(load)           // library files, from JavaScript
file.exportObjects([], {linked: true})   // `blendex export object --linked`
```

- **`loadBlendex(wasmBytes)`** instantiates a module. Each module has its own memory, and
  any number of files can be open in it.
- **`open(bytes, name)`** copies the bytes into wasm memory once, inflates gzip or zstd,
  and indexes the file. `name` is what the documents report as `file`. Nothing else is
  decoded until a call asks for it.
- **`allocInput(size)`** gives a `Uint8Array` view of wasm memory to fill directly (from
  a file read or a network stream, say). Then `open(name)` opens it without another copy.
  Don't use the view after that: it then aliases the file's bytes.
- **Text results:**
  - `info({pretty, maxItems})`;
  - `query(expr, {depth, maxItems, full, pretty})`;
  - `exportText(names, {kind, maxItems, pretty})`, where `kind` is `'mesh'` (the
    default), `'object'`, `'armature'` or `'material'`.

  Their defaults are the CLI's.
- **`exportMeshes(names, {buffers})`** returns the export document, parsed.
  - **By default it uses buffer mode** (`output-format.md`, "Buffer mode"). Each bulk
    array becomes `{$t, n, data}`, where `data` is a flat typed array of `n` times the
    type's component count: `Float32Array` for float types, `Int32Array`, `Int16Array`,
    `Int8Array`, or `Uint8Array` for `bool`, `color_byte` and `string`.
  - **With `buffers: false`** it is `JSON.parse` of the JSON export.
- **`normals: 'all'`** (any mesh export) writes `corner_normals` for every mesh with faces,
  as the CLI's `--normals` does. The default, `'custom'`, writes them only for meshes with
  custom normals.
- **`exportObjects(names)` and `exportArmatures(names)`** return the object and
  armature documents (`data-model-scene.md`), parsed. They have no buffer mode.
- **`exportMaterials(names)`** returns the material document (`data-model-material.md`),
  parsed: the materials and the node groups they use. No buffer mode either.
- **Libraries:** the module has no file system, so library files come from JavaScript.
  - `loadLibraries(load)` calls `load(path)` for every library file needed, including the
    libraries of libraries. `load` returns the bytes, or `null` for a missing file.
  - `libraryRequests()` and `provideLibrary(path, bytes | null)` do the same one step at
    a time.
  - `//` paths are resolved against the `name` given to `open`, so give it the file's
    path.
  - `linked: true` (any export) does what the CLI's `--linked` does.
  - See [libraries.md](libraries.md).
- **Streaming:** `infoTo`, `queryTo` and `exportTo` (with `kind`; `exportMeshesTo` is
  the mesh shorthand) pass the output to an
  `OutputSink` as it is written:
  - `text(bytes)` receives JSON in chunks of about 1 MiB;
  - `binary(bytes)` receives the buffer-mode stream.

  Nothing is held whole in wasm memory or in JS, which suits very large files.
- **Freeing:** `using` (or `close()`) frees a file's memory. Garbage collection does too,
  eventually.

## Errors

- **Every failure throws a `BlendexError`.** Its `code` is the CLI's error code: `usage`,
  `io`, `format`, `unsupported` or `query`. For format errors, `offset` is the byte
  position in the decompressed file.
- **An `OutputSink` that throws** fails the call with code `io`, and the message includes
  the sink's.
- **A wasm trap** (memory exhausted, for instance) throws code `trap`. The module is
  unusable after that, so load it again. Any allocation that fails aborts, so a module
  never carries on with corrupted memory.

## Limits

- **Memory is at most 1 GB per module, and never shrinks.** wasm memory grows on demand
  and can't be given back. Load a new module to reclaim it.
  - **Opening a file** holds its bytes: the file's size if uncompressed, or the stored
    size plus the inflated size while a compressed file is inflated (the stored copy is
    freed afterwards).
  - **An export** also holds one mesh's model at a time. Its output streams, so its size
    does not matter.
  - **In practice:** `Fox Five.blend` (178 MB, 259 MB of JSON) exports in both modes
    within a few seconds.
- **Inputs are limited to 4 GiB,** but the memory limit bites first.
- **No threads, and no file system:** every byte arrives from JS, and the module never
  starts a thread.
- **Browsers:** the module needs a shared `WebAssembly.Memory`. Browsers allow that only
  on cross-origin-isolated pages, which are served with the
  `Cross-Origin-Opener-Policy: same-origin` and
  `Cross-Origin-Embedder-Policy: require-corp` headers.
- **Several modules can be loaded.** The generated bindings call through litestl's one
  active backend, and each `Blendex` call switches it to its own module first.
- **Module size:** about 10 MB, of which roughly 8.5 MB is DWARF debug information from
  the RelWithDebInfo build. Strip it for distribution (for instance with
  `llvm-objcopy --strip-debug`).
