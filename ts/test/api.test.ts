/**
 * Tests for the TypeScript API (ts/src/index.ts), run by ts/run.mjs.
 *
 * - Without the corpus: errors, a synthetic file, and a failing output sink.
 * - With the corpus ($BLENDEX_CORPUS): the API's output must equal blendex.exe's,
 *   byte for byte, for info, queries and exports in both JSON and buffer mode.
 * - A large file must export in both modes without running out of wasm memory.
 *
 * Environment: BLENDEX_WASM (the module), BLENDEX_EXE (the native CLI), BLENDEX_CORPUS.
 */
import {spawnSync} from 'node:child_process'
import {createHash} from 'node:crypto'
import {existsSync, mkdtempSync, openSync, closeSync, readFileSync, readdirSync, rmSync, statSync} from 'node:fs'
import {tmpdir} from 'node:os'
import {join} from 'node:path'
import {before, describe, test} from 'node:test'
import assert from 'node:assert/strict'

import {Blendex, BlendexError, loadBlendex} from '../src/index'

const WASM = process.env.BLENDEX_WASM ?? ''
const EXE = process.env.BLENDEX_EXE ?? ''
const CORPUS = process.env.BLENDEX_CORPUS ?? 'C:/blender/characters'

const MVP = [
  'pipe fox.blend',
  'CharacterBleh.blend',
  'GISphereTestRoom.blend',
  'MarbleTest.blend',
  'cycles test.blend',
  'Worm.blend',
  'BaseMesh2.blend',
  'HandModel.blend',
  'Body3C.blend',
  'NormalMapExample.blend',
  'FanRemoteHolder.blend', // zstd
]
const LARGE = 'Fox Five.blend'

let bx: Blendex

before(async () => {
  bx = await loadBlendex(readFileSync(WASM))
})

/* ---- a synthetic file: header, an SDNA block and ENDB ---- */

function minimalBlend(): Uint8Array {
  const out: number[] = []
  const u8 = (...v: number[]) => out.push(...v)
  const i16 = (v: number) => u8(v & 255, (v >> 8) & 255)
  const i32 = (v: number) => u8(v & 255, (v >> 8) & 255, (v >> 16) & 255, (v >>> 24) & 255)
  const str = (s: string) => u8(...[...s].map((c) => c.charCodeAt(0)))
  const align = () => {
    while (out.length % 4) u8(0)
  }
  const dna: number[] = []
  {
    const save = out.splice(0)
    str('SDNANAME')
    i32(1)
    str('x\0')
    align()
    str('TYPE')
    i32(2)
    str('int\0Dummy\0')
    align()
    str('TLEN')
    i16(4)
    i16(4)
    align()
    str('STRC')
    i32(1)
    i16(1) // Dummy
    i16(1) // one member
    i16(0) // int
    i16(0) // x
    dna.push(...out.splice(0))
    out.push(...save)
  }
  const block = (code: string, body: number[]) => {
    str(code)
    i32(body.length)
    i32(0x1000)
    i32(0) // old address, 8 bytes
    i32(0) // SDNA index
    i32(1) // count
    u8(...body)
  }
  str('BLENDER-v280')
  block('DNA1', dna)
  block('ENDB', [])
  return new Uint8Array(out)
}

describe('without the corpus', () => {
  test('bytes that are not a .blend file are a format error', () => {
    assert.throws(
      () => bx.open(new TextEncoder().encode('not a blend file at all')),
      (e: unknown) => e instanceof BlendexError && e.code === 'format'
    )
  })

  test('empty input is a format error', () => {
    assert.throws(
      () => bx.open(new Uint8Array(0)),
      (e: unknown) => e instanceof BlendexError && e.code === 'format'
    )
  })

  test('a synthetic file opens, queries and exports', () => {
    using f = bx.open(minimalBlend(), 'tiny.blend')
    const info = JSON.parse(f.info())
    assert.equal(info.file, 'tiny.blend')
    assert.equal(info.dna.structs, 1)
    assert.equal(f.query('mesh[*].name', {pretty: false}), '[]\n')
    const doc = f.exportMeshes()
    assert.deepEqual(doc.meshes, [])
    assert.deepEqual(doc.linked, [])
    assert.equal(doc.buffer?.bytes, 0)
  })

  test('objects and armatures export from a synthetic file', () => {
    using f = bx.open(minimalBlend(), 'tiny.blend')
    const objects = f.exportObjects()
    assert.deepEqual(objects.objects, [])
    assert.deepEqual(objects.collections, [])
    assert.deepEqual(objects.scenes, [])
    assert.deepEqual(f.exportArmatures().armatures, [])
    const materials = f.exportMaterials()
    assert.deepEqual(materials.materials, [])
    assert.deepEqual(materials.node_groups, [])
    assert.throws(
      () => f.exportTo({text() {}}, [], {kind: 'object', buffers: true}),
      (e: unknown) => e instanceof BlendexError && e.code === 'usage'
    )
    assert.throws(
      () => f.exportText([], {kind: 'object', normals: 'all'}),
      (e: unknown) => e instanceof BlendexError && e.code === 'usage' && /normals/.test(e.message)
    )
    assert.throws(
      () => f.exportText([], {kind: 'scene' as any}),
      (e: unknown) => e instanceof BlendexError && e.code === 'usage' && /scene/.test(e.message)
    )
  })

  test('a bad query is a query error', () => {
    using f = bx.open(minimalBlend())
    assert.throws(
      () => f.query('mesh[*'),
      (e: unknown) => e instanceof BlendexError && e.code === 'query'
    )
  })

  test('an unknown mesh name is a query error', () => {
    using f = bx.open(minimalBlend())
    assert.throws(
      () => f.exportMeshes(['NoSuchMesh']),
      (e: unknown) => e instanceof BlendexError && e.code === 'query' && /NoSuchMesh/.test(e.message)
    )
  })

  test('an output that throws fails the call with its message', () => {
    using f = bx.open(minimalBlend())
    assert.throws(
      () =>
        f.infoTo({
          text() {
            throw new Error('disk full')
          },
        }),
      (e: unknown) => e instanceof BlendexError && e.code === 'io' && /disk full/.test(e.message)
    )
    // The module still works afterwards.
    assert.equal(JSON.parse(f.info()).dna.structs, 1)
  })

  test('an input too large for wasm memory is an error, not a trap', () => {
    assert.throws(
      () => bx.allocInput(0xf0000000),
      (e: unknown) => e instanceof BlendexError && e.code === 'unsupported'
    )
    using f = bx.open(minimalBlend())
    assert.equal(JSON.parse(f.info()).dna.structs, 1)
  })

  test('a trap poisons only its own module', async () => {
    // A RuntimeError raised inside a foreign call is rethrown as a trap would be.
    const other = await loadBlendex(readFileSync(WASM))
    using f = other.open(minimalBlend())
    assert.throws(
      () =>
        f.infoTo({
          text() {
            throw new WebAssembly.RuntimeError('simulated trap')
          },
        }),
      (e: unknown) => e instanceof BlendexError && e.code === 'trap'
    )
    assert.throws(() => other.open(minimalBlend()), (e: unknown) => e instanceof BlendexError && e.code === 'trap')
    using g = bx.open(minimalBlend())
    assert.equal(JSON.parse(g.info()).dna.structs, 1)
  })

  test('allocInput opens bytes written straight into wasm memory', () => {
    const bytes = minimalBlend()
    const input = bx.allocInput(bytes.length)
    input.view.set(bytes)
    using f = input.open('direct.blend')
    assert.equal(JSON.parse(f.info()).file, 'direct.blend')
    assert.throws(() => input.open(), BlendexError)
  })
})

/* ---- the corpus: same bytes as the CLI ---- */

function findCorpus(name: string): string | undefined {
  if (!existsSync(CORPUS)) {
    return undefined
  }
  const stack = [CORPUS]
  while (stack.length) {
    const dir = stack.pop()!
    for (const e of readdirSync(dir, {withFileTypes: true})) {
      const p = join(dir, e.name)
      if (e.isDirectory()) {
        stack.push(p)
      } else if (e.name === name) {
        return p
      }
    }
  }
  return undefined
}

/** Runs the CLI; returns stdout. Large outputs go through a temporary file. */
function cli(args: string[]): Buffer {
  const dir = mkdtempSync(join(tmpdir(), 'blendex-test-'))
  const file = join(dir, 'out')
  const fd = openSync(file, 'w')
  try {
    const r = spawnSync(EXE, args, {stdio: ['ignore', fd, 'pipe']})
    assert.equal(r.status, 0, `blendex ${args.join(' ')} failed: ${r.stderr}`)
  } finally {
    closeSync(fd)
  }
  const out = readFileSync(file)
  rmSync(dir, {recursive: true, force: true})
  return out
}

function same(ours: string | Uint8Array, theirs: Buffer, what: string) {
  const a = typeof ours === 'string' ? Buffer.from(ours, 'utf8') : Buffer.from(ours)
  if (!a.equals(theirs)) {
    let i = 0
    while (i < a.length && a[i] === theirs[i]) i++
    assert.fail(`${what}: differs at byte ${i} of ${a.length} / ${theirs.length}: ` +
      `${JSON.stringify(a.subarray(i, i + 60).toString())} vs ` +
      `${JSON.stringify(theirs.subarray(i, i + 60).toString())}`)
  }
}

describe('with the corpus: the same output as blendex.exe', () => {
  for (const name of MVP) {
    const path = findCorpus(name)
    test(name, {skip: !path || !EXE ? 'corpus or CLI not available' : false}, () => {
      using f = bx.open(readFileSync(path!), path!)
      same(f.info(), cli(['info', path!]), 'info')
      same(f.info({pretty: false, maxItems: 3}), cli(['info', path!, '--compact', '--max-items', '3']), 'info --max-items 3')
      same(f.query('object[*]', {pretty: false}), cli(['query', path!, 'object[*]', '--compact']), 'query object[*]')
      same(f.query('mesh[*].name'), cli(['query', path!, 'mesh[*].name']), 'query mesh[*].name')
      same(f.exportText([], {pretty: false}), cli(['export', 'mesh', path!, '--compact']), 'export')
      for (const kind of ['object', 'armature', 'material'] as const) {
        same(f.exportText([], {kind, pretty: false}), cli(['export', kind, path!, '--compact']), `export ${kind}`)
      }
      same(
        f.exportText([], {pretty: false, normals: 'all'}),
        cli(['export', 'mesh', path!, '--compact', '--normals']),
        'export mesh --normals'
      )

      const dir = mkdtempSync(join(tmpdir(), 'blendex-test-'))
      try {
        const bin = join(dir, 'buffer.bin')
        const manifest = cli(['export', 'mesh', path!, '--compact', '--buffer', bin])
        const text: Uint8Array[] = []
        const binary: Uint8Array[] = []
        f.exportMeshesTo({text: (b) => text.push(b), binary: (b) => binary.push(b)}, [], {pretty: false, buffers: true})
        same(Buffer.concat(text), manifest, 'buffer-mode manifest')
        same(Buffer.concat(binary), readFileSync(bin), 'buffer-mode bytes')

        // The parsed export holds the same values as the JSON export.
        const parsed = f.exportMeshes()
        const json = JSON.parse(f.exportText([], {pretty: false}))
        assert.equal(parsed.meshes.length, json.meshes.length)
        for (let m = 0; m < json.meshes.length; m++) {
          const a = parsed.meshes[m].topology?.corner_verts
          const b = json.meshes[m].topology?.corner_verts
          if (a && b) {
            assert.deepEqual(Array.from(a.data as ArrayLike<number>), b.data)
          }
        }
      } finally {
        rmSync(dir, {recursive: true, force: true})
      }
    })
  }

  const one = findCorpus('Worm.blend')
  test('pretty export and a named mesh match', {skip: !one || !EXE ? 'corpus or CLI not available' : false}, () => {
    using f = bx.open(readFileSync(one!), one!)
    same(f.exportText(), cli(['export', 'mesh', one!]), 'pretty export')
    const names: string[] = JSON.parse(f.query('mesh[*].name', {pretty: false}))
    const pick = names.slice(0, 2)
    same(f.exportText(pick, {pretty: false}), cli(['export', 'mesh', one!, ...pick, '--compact']), 'named export')
    same(f.exportText([], {kind: 'armature'}), cli(['export', 'armature', one!]), 'pretty armature export')
    same(f.exportText([], {kind: 'material'}), cli(['export', 'material', one!]), 'pretty material export')
    const mat = f.exportMaterials()
    assert.ok(mat.materials.length > 0)
    assert.ok(mat.materials[0].node_tree.nodes.length > 0)
    const rig = f.exportObjects(['Armature'])
    assert.equal(rig.objects.length, 1)
    assert.equal(rig.objects[0].type, 'armature')
    assert.ok(rig.objects[0].pose.length > 0)
  })
})

describe('with the corpus: libraries', () => {
  /* The library statuses' messages say why a file is missing, which differs between the
   * CLI (the disk) and the API (the loader). */
  const withoutMessages = (text: string | Buffer) => {
    const doc = JSON.parse(text.toString())
    for (const l of doc.libraries ?? []) {
      delete l.message
    }
    return doc
  }
  const scene = findCorpus('Scene1.blend')
  test('loadLibraries follows libraries of libraries, as the CLI does', {skip: !scene || !EXE ? 'corpus or CLI not available' : false}, async () => {
    using f = bx.open(readFileSync(scene!), scene!)
    const asked: string[] = []
    await f.loadLibraries((p) => {
      asked.push(p)
      return existsSync(p) ? readFileSync(p) : null
    })
    assert.deepEqual(f.libraryRequests(), [])
    assert.ok(asked.some((p) => /ToonShadingTests\.blend$/.test(p)), 'a library of a library is asked for')
    same(f.query('$libraries[*].status', {pretty: false}), cli(['query', scene!, '$libraries[*].status', '--compact']), '$libraries')
    same(f.query('$linked[*].name', {pretty: false, full: true}), cli(['query', scene!, '$linked[*].name', '--compact', '--full']), '$linked')
    for (const kind of ['mesh', 'object', 'material'] as const) {
      assert.deepEqual(
        withoutMessages(f.exportText([], {kind, pretty: false, linked: true})),
        withoutMessages(cli(['export', kind, scene!, '--compact', '--linked'])),
        `export ${kind} --linked`
      )
    }
  })

  test('a library that is not provided is missing', {skip: !scene ? 'corpus not available' : false}, () => {
    using f = bx.open(readFileSync(scene!), scene!)
    const statuses: string[] = JSON.parse(f.query('$libraries[*].status', {pretty: false}))
    assert.ok(statuses.length > 0 && statuses.every((s) => s === 'missing'))
    const doc = f.exportObjects([], {linked: true})
    assert.ok(!doc.objects.some((o) => o.library), 'nothing is exported from a missing library')
  })
})

describe('a large file', () => {
  const path = findCorpus(LARGE)
  test(LARGE, {skip: !path || !EXE ? 'corpus or CLI not available' : false}, () => {
    const size = statSync(path!).size
    using f = bx.open(readFileSync(path!), path!)

    // JSON mode streams: hash the chunks rather than holding hundreds of MB.
    const ours = createHash('sha256')
    let bytes = 0
    f.exportMeshesTo({text: (b) => (ours.update(b), (bytes += b.length))}, [], {pretty: false})
    const theirs = createHash('sha256').update(cli(['export', 'mesh', path!, '--compact'])).digest('hex')
    assert.equal(ours.digest('hex'), theirs, `JSON export of ${bytes} bytes differs from the CLI`)

    const doc = f.exportMeshes()
    assert.ok(doc.meshes.length > 0)
    assert.ok((doc.buffer?.bytes ?? 0) > 0)
    assert.ok(bx.memorySize() <= 1 << 30, `wasm memory ${bx.memorySize()} for a ${size}-byte file`)
  })
})
