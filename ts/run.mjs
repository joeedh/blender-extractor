// Builds and tests the TypeScript API:
//
//   node ts/run.mjs [--gen-exe PATH] [--wasm PATH] [--exe PATH]
//
// 1. blendex_gen_ts writes the generated bindings to ts/generated/.
// 2. tsc type-checks them with the litestl runtime, src/ and test/.
// 3. esbuild bundles the tests.
// 4. node --test runs them against the wasm module.
//
// Defaults are the windows and wasm build trees. Exits 77 (skipped) when the wasm
// module has not been built. Needs `npm ci` in ts/ first.
import {spawnSync} from 'node:child_process'
import {existsSync, mkdirSync, rmSync} from 'node:fs'
import {dirname, join, resolve} from 'node:path'
import {fileURLToPath} from 'node:url'
import {parseArgs} from 'node:util'

const here = dirname(fileURLToPath(import.meta.url))
const root = resolve(here, '..')
const exeSuffix = process.platform === 'win32' ? '.exe' : ''
const native = join(root, 'build', process.platform === 'win32' ? 'windows' : 'linux', 'src')

const {values: opts} = parseArgs({
  options: {
    'gen-exe': {type: 'string', default: join(native, `blendex_gen_ts${exeSuffix}`)},
    wasm: {type: 'string', default: join(root, 'build', 'wasm', 'src', 'bind', 'blendex.wasm')},
    exe: {type: 'string', default: join(native, `blendex${exeSuffix}`)},
  },
})

if (!existsSync(opts.wasm)) {
  console.log(`skipped: no wasm module at ${opts.wasm} (build the wasm preset)`)
  process.exit(77)
}
const bin = (name) => join(here, 'node_modules', '.bin', process.platform === 'win32' ? `${name}.cmd` : name)
if (!existsSync(bin('tsc'))) {
  console.error(`missing dev dependencies: run "npm ci" in ${here}`)
  process.exit(2)
}

const run = (cmd, args, env = {}) => {
  const options = {stdio: 'inherit', env: {...process.env, ...env}}
  // Windows runs .cmd shims only through a shell, which needs the quoting.
  const r = cmd.endsWith('.cmd')
    ? spawnSync([cmd, ...args].map((a) => `"${a}"`).join(' '), {...options, shell: true})
    : spawnSync(cmd, args, options)
  return r.status ?? 1
}
const step = (name, status) => {
  if (status !== 0) {
    console.error(`${name} failed`)
    process.exit(1)
  }
}

const generated = join(here, 'generated')
rmSync(generated, {recursive: true, force: true})
mkdirSync(generated, {recursive: true})
console.log('== generate bindings')
step('blendex_gen_ts', run(resolve(opts['gen-exe']), [generated]))

console.log('== tsc')
step('tsc', run(bin('tsc'), ['-p', join(here, 'tsconfig.json')]))

console.log('== esbuild')
const out = join(root, 'build', 'ts')
mkdirSync(out, {recursive: true})
const bundle = join(out, 'api.test.mjs')
step(
  'esbuild',
  run(bin('esbuild'), [
    join(here, 'test', 'api.test.ts'),
    '--bundle',
    '--platform=node',
    '--format=esm',
    '--target=node22',
    `--alias:@litestl/typescript-runtime=${join(root, 'extern', 'litestl', 'binding', 'typescriptRuntime', 'index.ts')}`,
    `--alias:blendex-generated=${generated}`,
    `--outfile=${bundle}`,
    '--log-level=warning',
  ])
)

console.log('== node --test')
step(
  'tests',
  run(process.execPath, ['--test', '--test-reporter=spec', bundle], {
    BLENDEX_WASM: resolve(opts.wasm),
    BLENDEX_EXE: existsSync(opts.exe) ? resolve(opts.exe) : '',
  })
)
