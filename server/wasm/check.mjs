// Plays the scripts of server/oracle/scripts in WebAssembly, with the game interpreted and compiled, compares
// both with the C server's recordings and times the server's frames.
//   . tools/env.sh && QB_EMSDK=$QB_EMSDK node server/wasm/check.mjs [script ...]
import { execFileSync } from 'node:child_process'
import { cpSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { createPrograms } from '../../web/js/vm.js'

const here = dirname(fileURLToPath(import.meta.url))
const source = dirname(here)
const root = dirname(source)
const PACKAGES = ['q', 'assets', 'vm', 'cm', 'aas', 'bot', 'sound', 'server']
const DRIVER = ['match_driver', 'player']
const PAKS = ['pak0', 'pak1-maps', 'pak6-misc', 'pak6-patch085', 'pak6-patch088']
// Frames before this clock load the map and bring in the bots.
const TIMED_FROM = 30000

function build() {
  const tmp = mkdtempSync(join(tmpdir(), 'server-wasm-'))
  try {
    writeFileSync(join(tmp, 'workspace.blood'), 'Workspace { members: ' + JSON.stringify(PACKAGES) + ' }\n')
    cpSync(join(root, 'package.lock'), join(tmp, 'package.lock'))
    for (const p of PACKAGES) {
      mkdirSync(join(tmp, p))
      for (const f of readdirSync(join(root, p))) if (f.endsWith('.blood') && !f.endsWith('_tests.blood')) cpSync(join(root, p, f), join(tmp, p, f))
    }
    for (const d of DRIVER) cpSync(join(source, d + '_tests.blood'), join(tmp, 'server', d + '.blood'))
    writeFileSync(join(tmp, 'server/play.blood'), readFileSync(join(here, 'play.txt')))
    const manifest = readFileSync(join(source, 'package.blood'), 'utf8')
    writeFileSync(join(tmp, 'server/package.blood'), manifest.replace(/\}\s*$/, '    ffi: Ffi { symbols: ["js_*", "qb_*"], common: Link { ld_flags: ["--allow-undefined"] } }\n}\n'))
    const out = join(tmp, 'server.wasm')
    execFileSync('blood', ['build', 'server', '--target', 'wasm32-unknown-unknown', '--emit', 'cdylib', '-o', out], {
      cwd: tmp, stdio: ['ignore', 'inherit', 'inherit'],
      env: { ...process.env, BLOOD_CC: process.env.QB_EMSDK + '/clang', BLOOD_WASM_LD: process.env.QB_EMSDK + '/wasm-ld' },
    })
    return readFileSync(out)
  } finally {
    if (process.env.KEEP) console.log(tmp)
    else rmSync(tmp, { recursive: true, force: true })
  }
}

const engineModule = await WebAssembly.compile(build())
const arena = /const OPENARENA: str = "(.*)"/.exec(readFileSync(join(root, 'q/paths.blood'), 'utf8'))[1]
const handles = readFileSync(join(source, 'oracle/fixtures/handles.txt'))
let failed = 0

async function play(name, compiled) {
  const programs = createPrograms()
  let e, taken
  const env = { ...programs.imports, js_take: (at, n) => { taken = Buffer.from(new Uint8Array(e.memory.buffer, at >>> 0, n >>> 0)) } }
  for (const i of WebAssembly.Module.imports(engineModule)) env[i.name] ??= () => { throw new Error('called ' + i.name) }
  e = (await WebAssembly.instantiate(engineModule, { env })).exports
  e.__wasm_call_ctors?.()
  programs.attach(e)
  const put = (bytes) => {
    const p = e.blood_alloc(Math.max(bytes.length, 1), 16) >>> 0
    new Uint8Array(e.memory.buffer).set(bytes, p)
    return [p, bytes.length]
  }
  const files = e.qb_files()
  for (const p of PAKS) if (!e.qb_pak(files, ...put(Buffer.from(p + '.pk3')), ...put(readFileSync(join(arena, 'baseoa', p + '.pk3'))))) throw new Error('cannot mount ' + p)
  const h = e.qb_match(files, ...put(readFileSync(join(source, 'oracle/scripts', name + '.txt'))), ...put(handles))
  if (!h) throw new Error(name + ': ' + taken)
  const times = [], slow = []
  let modules = 0, last = 0
  while (e.qb_begin(h)) {
    const start = performance.now()
    e.qb_serve(h)
    const took = performance.now() - start
    if (e.qb_clock(h) >= TIMED_FROM) times.push(took), slow.push([took, e.qb_clock(h)])
    if (e.qb_finish(h) && compiled) {
      const base = e.qb_compile(h)
      if (!base) throw new Error(name + ': the game does not compile')
      if (last) programs.release(last)
      last = programs.addNow(taken, base)
      e.qb_use(h, last)
      modules++
    }
  }
  e.qb_report(h)
  const got = taken.toString().split('\n'), want = readFileSync(join(source, 'oracle/fixtures', name + '.txt'), 'utf8').trimEnd().split('\n')
  let same = 0
  while (same < got.length && same < want.length && got[same] === want[same]) same++
  const equal = same === got.length && same === want.length
  if (!equal) { failed++; console.log('  C:     ' + want[same] + '\n  Blood: ' + got[same]) }
  if (compiled && !modules) { failed++; console.log('  the game was never compiled') }
  times.sort((a, b) => a - b)
  const at = (part) => times[Math.min(times.length - 1, Math.floor(times.length * part))].toFixed(3)
  const mean = (times.reduce((a, b) => a + b, 0) / times.length).toFixed(3)
  console.log(name.padEnd(20), (compiled ? 'compiled' : 'interpreted').padEnd(12), (equal ? 'equals C' : 'DIFFERS at line ' + (same + 1)).padEnd(10),
    `${times.length} frames: mean ${mean} ms, median ${at(0.5)}, 99% ${at(0.99)}, longest ${at(1)}; ${(e.memory.buffer.byteLength / 1048576).toFixed(0)} MB`)
  if (process.env.SLOW) for (const [took, clock] of slow.sort((a, b) => b[0] - a[0]).slice(0, 10)) console.log(`  ${took.toFixed(2)} ms at clock ${clock}`)
}

const names = process.argv.slice(2)
for (const name of names.length ? names : ['oa_dm1', 'long_oa_dm6']) for (const compiled of [false, true]) await play(name, compiled)
if (failed) process.exitCode = 1
