/**
 * blendex for JavaScript: open a .blend file from bytes, then run `info`, `query` and
 * `export` on it, with the same output as the CLI (docs/typescript.md).
 *
 * This module is a thin layer over the bindings litestl generates (`blendex-generated/`);
 * all marshalling is litestl's. It adds loading, input buffers, collecting the streamed
 * output, and errors.
 */
import {
  BindingManager,
  createWasmHelpers,
  instantiateWasi,
  setBindingBackend,
  WasmBindingBackend,
} from '@litestl/typescript-runtime'
import type {Blend} from 'blendex-generated/blendex/Blend'
import {lastError, open as openInput} from 'blendex-generated/blendex/functions'
import type {InputBuffer} from 'blendex-generated/blendex/InputBuffer'
import type {OutputImpl} from 'blendex-generated/blendex/Output'

/** A failure reported by blendex. `code` is one of the CLI's error codes (`usage`, `io`,
 * `format`, `unsupported`, `query`), or `trap` when the module itself failed. */
export class BlendexError extends Error {
  constructor(
    public code: string,
    message: string,
    /** Byte offset in the (decompressed) file, for format errors. */
    public offset?: number
  ) {
    super(message)
    this.name = 'BlendexError'
  }
}

/** Receives a document as it is written. `text` gets JSON in chunks of about 1 MiB;
 * `binary` gets buffer-mode bytes (docs/output-format.md, "Buffer mode"). */
export interface OutputSink {
  text(bytes: Uint8Array): void
  binary?(bytes: Uint8Array): void
}

export interface InfoOptions {
  /** Indented output (default true). */
  pretty?: boolean
  /** ID names listed per type before eliding (default 64). */
  maxItems?: number
}

export interface QueryOptions extends InfoOptions {
  /** Levels of nested data to expand (default 2). */
  depth?: number
  /** Never elide (default false). */
  full?: boolean
}

/** The kinds of export document (docs/data-model.md). */
export type ExportKind = 'mesh' | 'object' | 'armature' | 'material'

export interface ExportOptions {
  /** Which document exportText() and exportTo() write (default 'mesh'). */
  kind?: ExportKind
  /** Indented output (default true for text, false for parsed exports). */
  pretty?: boolean
  /** Elide mesh bulk arrays longer than this (default: never). Ignored with `buffers`. */
  maxItems?: number
  /** Buffer mode, meshes only: bulk arrays go to `binary` instead of into the JSON. */
  buffers?: boolean
  /** Meshes only: which meshes get `corner_normals`. 'custom' (the default) gives them for
   * meshes with custom normals, 'all' for every mesh with faces. */
  normals?: 'custom' | 'all'
  /** Also export the IDs Blender would load from the file's libraries (those provided
   * with loadLibraries()), each with `library`, and add a `libraries` list. */
  linked?: boolean
}

/** Gets a library file's bytes for loadLibraries(), or null if it is not available.
 * `path` is the library's path with `//` resolved against the name given to open(). */
export type LibraryLoader = (path: string) => Uint8Array | null | Promise<Uint8Array | null>

/** A bulk array of the export model. In a parsed buffer-mode export, `data` is a flat
 * typed array of `n` elements times the type's component count. */
export interface BulkArray {
  $t: string
  n: number
  data: ArrayLike<number> | unknown[]
}

/** The `export mesh` document (docs/data-model.md). */
export interface ExportDocument {
  file: string
  blender: string
  meshes: any[]
  linked: any[]
  /** With `linked`: the libraries the file needs, and whether they opened. */
  libraries?: any[]
  buffer?: {bytes: number}
}

/** The `export object` document (docs/data-model.md). */
export interface ObjectDocument {
  file: string
  blender: string
  objects: any[]
  collections: any[]
  scenes: any[]
  linked: any[]
  /** With `linked`: the libraries the file needs, and whether they opened. */
  libraries?: any[]
}

/** The `export armature` document (docs/data-model-scene.md). */
export interface ArmatureDocument {
  file: string
  blender: string
  armatures: any[]
  linked: any[]
  /** With `linked`: the libraries the file needs, and whether they opened. */
  libraries?: any[]
}

/** The `export material` document (docs/data-model-material.md). */
export interface MaterialDocument {
  file: string
  blender: string
  materials: any[]
  node_groups: any[]
  linked: any[]
  /** With `linked`: the libraries the file needs, and whether they opened. */
  libraries?: any[]
}

export interface InputView {
  /** Fill this, then call open(). It views wasm memory: don't keep it after open(). */
  view: Uint8Array
  open(name?: string): BlendFile
  /** Frees the bytes without opening them. */
  discard(): void
}

/** Element arrays for buffer-mode types, by `$t` (docs/data-model.md, "Types"). */
const TYPED: Record<string, (b: ArrayBuffer, offset: number, n: number) => ArrayLike<number>> = {
  bool: (b, o, n) => new Uint8Array(b, o, n),
  int8: (b, o, n) => new Int8Array(b, o, n),
  string: (b, o, n) => new Uint8Array(b, o, n),
  color_byte: (b, o, n) => new Uint8Array(b, o, n),
  int16x2: (b, o, n) => new Int16Array(b, o, n / 2),
  int32: (b, o, n) => new Int32Array(b, o, n / 4),
  int32x2: (b, o, n) => new Int32Array(b, o, n / 4),
}
const floatArray = (b: ArrayBuffer, o: number, n: number) => new Float32Array(b, o, n / 4)

function concat(chunks: Uint8Array[]): Uint8Array {
  let size = 0
  for (const c of chunks) {
    size += c.length
  }
  const out = new Uint8Array(size)
  let at = 0
  for (const c of chunks) {
    out.set(c, at)
    at += c.length
  }
  return out
}

/** Replaces each `{"$t", "n", "buffer": {offset, bytes}}` with `{$t, n, data}`. */
function attachBuffers(value: any, buffer: ArrayBuffer): any {
  if (Array.isArray(value)) {
    for (let i = 0; i < value.length; i++) {
      value[i] = attachBuffers(value[i], buffer)
    }
    return value
  }
  if (value === null || typeof value !== 'object') {
    return value
  }
  if (typeof value.$t === 'string' && value.buffer && typeof value.buffer.offset === 'number') {
    const make = TYPED[value.$t] ?? floatArray
    return {$t: value.$t, n: value.n, data: make(buffer, value.buffer.offset, value.buffer.bytes)}
  }
  for (const k of Object.keys(value)) {
    value[k] = attachBuffers(value[k], buffer)
  }
  return value
}

class Collector implements OutputImpl {
  text_: Uint8Array[] = []
  binary_: Uint8Array[] = []
  text(bytes: ArrayLike<number>) {
    this.text_.push(bytes as Uint8Array)
  }
  binary(bytes: ArrayLike<number>) {
    this.binary_.push(bytes as Uint8Array)
  }
  textString() {
    return new TextDecoder().decode(concat(this.text_))
  }
}

/** A loaded blendex module. Load one with loadBlendex(). */
export class Blendex {
  private dead = false

  /** @internal */
  constructor(
    private backend: WasmBindingBackend,
    private wasm: any
  ) {}

  /** Opens a .blend file (raw, gzip or zstd) from its bytes. `name` is reported as the
   * document's `file`, and library paths that start with `//` are resolved against it,
   * so give it a folder when the file links libraries ('scenes/main.blend'). The bytes
   * are copied into wasm memory once. */
  open(bytes: Uint8Array, name = ''): BlendFile {
    const input = this.allocInput(bytes.length)
    input.view.set(bytes)
    return input.open(name)
  }

  /** Allocates `size` bytes in wasm memory for a caller to fill directly (from a file
   * read or a network stream, say), avoiding a second copy in JS. */
  allocInput(size: number): InputView {
    // The view is taken after allocating, so the memory has already grown to cover it.
    const {buffer: input, view} = this.allocBuffer(size)
    let used = false
    return {
      view,
      open: (name = '') => {
        if (used) {
          throw new BlendexError('usage', 'this input was already opened or discarded')
        }
        used = true
        try {
          const blend = this.call(() => openInput(input, name))
          if (!blend) {
            throw this.lastError()
          }
          return new BlendFile(this, blend)
        } finally {
          input[Symbol.dispose]()
        }
      },
      discard: () => {
        if (!used) {
          used = true
          input[Symbol.dispose]()
        }
      },
    }
  }

  /** @internal An InputBuffer of `size` bytes and a view onto it, for the caller to fill
   * and dispose. */
  allocBuffer(size: number): {buffer: InputBuffer; view: Uint8Array} {
    if (!Number.isInteger(size) || size < 0 || size > 0xffffffff) {
      throw new BlendexError('usage', `cannot open ${size} bytes: the limit is 4 GiB`)
    }
    const buffer = this.call(
      () => this.backend.constructWith('blendex::InputBuffer', 'main', size) as InputBuffer
    )
    const ptr = this.call(() => buffer.data())
    if (size > 0 && !ptr) {
      buffer[Symbol.dispose]()
      throw new BlendexError('unsupported', `cannot allocate ${size} bytes in wasm memory`)
    }
    return {buffer, view: new Uint8Array(this.wasm.HEAPU8.buffer, ptr, size)}
  }

  /** Bytes of wasm memory in use. It grows up to 1 GiB and never shrinks. */
  memorySize(): number {
    return this.wasm.HEAPU8.buffer.byteLength
  }

  /** @internal Runs `fn` against this module, turning wasm traps into errors. */
  call<T>(fn: () => T): T {
    if (this.dead) {
      throw new BlendexError('trap', 'the wasm module failed earlier; load it again')
    }
    setBindingBackend(this.backend)
    try {
      return fn()
    } catch (e) {
      if (e instanceof WebAssembly.RuntimeError || (e as Error)?.name === 'WasiExit') {
        this.dead = true
        throw new BlendexError('trap', `the wasm module failed (${(e as Error).message}); load it again`)
      }
      throw e
    }
  }

  /** @internal Writes one document to `out` through `run`, which gets the handle. */
  stream(out: OutputSink, run: (handle: number) => boolean): void {
    const impl: OutputImpl = {
      text: (bytes) => out.text(bytes as Uint8Array),
      binary: (bytes) => out.binary?.(bytes as Uint8Array),
    }
    const handle = this.backend.foreignHandle(impl)
    if (!this.call(() => run(handle))) {
      throw this.lastError()
    }
  }

  /** @internal */
  lastError(): BlendexError {
    const text = this.call(() => lastError())
    try {
      const e = JSON.parse(text)
      return new BlendexError(e.error, e.message, e.offset)
    } catch {
      return new BlendexError('unsupported', text || 'unknown error')
    }
  }
}

/** An opened .blend file. Dispose it (or let it be collected) to free its memory. */
export class BlendFile {
  /** @internal */
  constructor(
    private module: Blendex,
    private blend: Blend
  ) {}

  /** The `info` document as JSON text (`blendex info`). */
  info(opts: InfoOptions = {}): string {
    const c = new Collector()
    this.infoTo(c, opts)
    return c.textString()
  }

  infoTo(out: OutputSink, opts: InfoOptions = {}): void {
    this.module.stream(out, (h) => this.blend.info(h, opts.pretty ?? true, opts.maxItems ?? 64))
  }

  /** A query's result as JSON text (`blendex query`, docs/query.md). */
  query(expr: string, opts: QueryOptions = {}): string {
    const c = new Collector()
    this.queryTo(c, expr, opts)
    return c.textString()
  }

  queryTo(out: OutputSink, expr: string, opts: QueryOptions = {}): void {
    this.module.stream(out, (h) =>
      this.blend.query(h, expr, opts.depth ?? 2, opts.maxItems ?? 64, opts.full ?? false, opts.pretty ?? true)
    )
  }

  /** The library files the file needs that have been neither provided nor refused.
   * Following links (in queries, and in exports with `linked`) uses the provided ones;
   * the rest are `missing`. */
  libraryRequests(): string[] {
    return JSON.parse(this.module.call(() => this.blend.libraryRequests()))
  }

  /** Supplies a library file's bytes (raw, gzip or zstd), or with null marks it missing. */
  provideLibrary(path: string, bytes: Uint8Array | null): void {
    if (bytes === null) {
      this.module.call(() => this.blend.refuseLibrary(path))
      return
    }
    const input = this.module.allocBuffer(bytes.length)
    try {
      input.view.set(bytes)
      this.module.call(() => this.blend.provideLibrary(path, input.buffer))
    } finally {
      input.buffer[Symbol.dispose]()
    }
  }

  /** Asks `load` for every library the file needs, including libraries of libraries,
   * until none is left. */
  async loadLibraries(load: LibraryLoader): Promise<void> {
    for (let requests = this.libraryRequests(); requests.length; requests = this.libraryRequests()) {
      for (const path of requests) {
        this.provideLibrary(path, await load(path))
      }
    }
  }

  /** An export document as JSON text, as `blendex export KIND` writes it (`opts.kind`,
   * default 'mesh'). Every ID of the kind when `names` is empty. With `buffers`, use
   * exportMeshes() or exportTo(). */
  exportText(names: string[] = [], opts: ExportOptions = {}): string {
    if (opts.buffers) {
      throw new BlendexError('usage', 'exportText() has no buffers; use exportMeshes()')
    }
    const c = new Collector()
    this.exportTo(c, names, opts)
    return c.textString()
  }

  /** The mesh export document, parsed. In buffer mode (the default here), bulk arrays
   * are typed arrays over one ArrayBuffer instead of JSON arrays. */
  exportMeshes(names: string[] = [], opts: ExportOptions = {}): ExportDocument {
    const buffers = opts.buffers ?? true
    const c = new Collector()
    this.exportTo(c, names, {...opts, kind: 'mesh', pretty: opts.pretty ?? false, buffers})
    const doc = JSON.parse(c.textString())
    if (!buffers) {
      return doc
    }
    return attachBuffers(doc, concat(c.binary_).buffer as ArrayBuffer)
  }

  /** The object export document, parsed: objects, collections and scenes. */
  exportObjects(names: string[] = [], opts: {linked?: boolean} = {}): ObjectDocument {
    return JSON.parse(this.exportText(names, {...opts, kind: 'object', pretty: false}))
  }

  /** The armature export document, parsed. */
  exportArmatures(names: string[] = [], opts: {linked?: boolean} = {}): ArmatureDocument {
    return JSON.parse(this.exportText(names, {...opts, kind: 'armature', pretty: false}))
  }

  /** The material export document, parsed: materials and the node groups they use. */
  exportMaterials(names: string[] = [], opts: {linked?: boolean} = {}): MaterialDocument {
    return JSON.parse(this.exportText(names, {...opts, kind: 'material', pretty: false}))
  }

  /** Streams an export document (`opts.kind`, default 'mesh') to `out`. */
  exportTo(out: OutputSink, names: string[] = [], opts: ExportOptions = {}): void {
    if (names.some((n) => n.includes('\0'))) {
      throw new BlendexError('usage', 'names cannot contain NUL')
    }
    this.module.stream(out, (h) =>
      this.blend.exportData(
        h,
        opts.kind ?? 'mesh',
        names.join('\0'),
        opts.maxItems ?? -1,
        opts.pretty ?? true,
        opts.buffers ?? false,
        opts.normals === 'all',
        opts.linked ?? false
      )
    )
  }

  /** exportTo() for meshes. */
  exportMeshesTo(out: OutputSink, names: string[] = [], opts: ExportOptions = {}): void {
    this.exportTo(out, names, {...opts, kind: 'mesh'})
  }

  [Symbol.dispose](): void {
    this.blend[Symbol.dispose]()
  }

  /** Frees the file now. */
  close(): void {
    this[Symbol.dispose]()
  }
}

/** Loads the blendex wasm module (`build/wasm/src/bind/blendex.wasm`). */
export async function loadBlendex(
  wasmBytes: BufferSource,
  opts: {stdout?: (line: string) => void; stderr?: (line: string) => void} = {}
): Promise<Blendex> {
  const mod = await instantiateWasi(wasmBytes, opts)
  const wasm = createWasmHelpers(mod, undefined) as any
  const mgrPtr = wasm.BX_GetManager()
  const error = wasm.LSTL_Manager_CheckFunctions(mgrPtr)
  if (error) {
    throw new BlendexError('unsupported', wasm.jsString(error))
  }
  const manager = new BindingManager(wasm, mgrPtr)
  manager.load()
  return new Blendex(new WasmBindingBackend(manager), wasm)
}
