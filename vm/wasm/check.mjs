// Runs every recorded trace through programs compiled to WebAssembly, and the interpreter as WebAssembly
// beside it, with web/js/vm.js as the host; then calls that go wrong, and random programs.
//   . tools/env.sh && QB_EMSDK=$QB_EMSDK node vm/wasm/check.mjs [seconds of random programs]
import { execFileSync } from 'node:child_process'
import { cpSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'
import { gunzipSync } from 'node:zlib'
import { createPrograms } from '../../web/js/vm.js'
import { faults, randomProgram } from './programs.mjs'

const here = dirname(fileURLToPath(import.meta.url))
const source = dirname(here)
const root = dirname(source)

const engineModule = await WebAssembly.compile(build())
console.log('engine with vm and q: imports ' + WebAssembly.Module.imports(engineModule).map((i) => i.name).join(', '))
let failed = 0
const check = (ok, what) => { if (!ok) { failed++; console.log('FAILED ' + what) } }

function build() {
  const tmp = mkdtempSync(join(tmpdir(), 'vm-wasm-'))
  try {
    for (const p of ['q', 'vm']) mkdirSync(join(tmp, p))
    writeFileSync(join(tmp, 'workspace.blood'), 'Workspace { members: ["q", "vm"] }\n')
    for (const p of ['q', 'vm']) for (const f of readdirSync(join(root, p))) if (f.endsWith('.blood') && !f.endsWith('_tests.blood')) cpSync(join(root, p, f), join(tmp, p, f))
    writeFileSync(join(tmp, 'vm/package.blood'), 'Package {\n    name: "vm"\n    caps: []\n    deps: [Dep { name: "q" }]\n    ffi: Ffi { symbols: ["js_*", "qb_*"], common: Link { ld_flags: ["--allow-undefined"] } }\n}\n')
    writeFileSync(join(tmp, 'vm/bench.blood'), readFileSync(join(here, 'bench.txt')))
    let replay = readFileSync(join(source, 'replay_tests.blood'), 'utf8')
    replay = replay.slice(0, replay.indexOf('priv fn fixture('))
      .replace('m.run()', 'm.run_native()').replaceAll(') fails { Mismatch }', ') needs { Native } fails { Mismatch }')
    writeFileSync(join(tmp, 'vm/replay.blood'), replay)
    const out = join(tmp, 'vm.wasm')
    execFileSync('blood', ['build', 'vm', '--target', 'wasm32-unknown-unknown', '--emit', 'cdylib', '-o', out], {
      cwd: tmp, stdio: ['ignore', 'inherit', 'inherit'],
      env: { ...process.env, BLOOD_CC: process.env.QB_EMSDK + '/clang', BLOOD_WASM_LD: process.env.QB_EMSDK + '/wasm-ld' },
    })
    return readFileSync(out)
  } finally {
    if (process.env.KEEP) console.log(tmp)
    else rmSync(tmp, { recursive: true, force: true })
  }
}

async function newEngine() {
  const programs = createPrograms()
  const g = { programs, taken: null }
  const env = { ...programs.imports, js_take: (at, n) => { g.taken = Buffer.from(new Uint8Array(g.e.memory.buffer, at >>> 0, n >>> 0)) } }
  for (const i of WebAssembly.Module.imports(engineModule)) env[i.name] ??= () => { throw new Error('called ' + i.name) }
  g.e = (await WebAssembly.instantiate(engineModule, { env })).exports
  g.e.__wasm_call_ctors?.()
  programs.attach(g.e)
  g.put = (bytes) => {
    const p = g.e.blood_alloc(Math.max(bytes.length, 1), 16) >>> 0
    new Uint8Array(g.e.memory.buffer).set(bytes, p)
    return [p, bytes.length]
  }
  g.text = (h, map = [0, 0]) => { g.e.qb_text(h, ...map); return Buffer.from(g.taken).toString() }
  return g
}

const paths = readFileSync(join(root, 'q/paths.blood'), 'utf8')
const path = (name) => new RegExp('const ' + name + ': str = "(.*)"').exec(paths)[1]
const fixture = (name) => gunzipSync(readFileSync(join(source, 'oracle/traces', name + '.gz')))
const NAMES = ['qagame', 'cgame', 'ui']
const sets = []
for (const [set, dir] of [['q3', path('QVM_DIR')], ['ta', path('TEAM_ARENA_QVM_DIR')]]) for (const n of NAMES) sets.push([set, n, readFileSync(join(dir, n + '.qvm'))])
for (const [set, pak] of [['oa081', 'baseoa/pak0'], ['oa085', 'baseoa/pak6-patch085'], ['oa088', 'baseoa/pak6-patch088'], ['oata', 'missionpack/mp-pak0']]) {
  for (const n of NAMES) sets.push([set, n, execFileSync('unzip', ['-p', join(path('OPENARENA'), pak + '.pk3'), 'vm/' + n + '.qvm'], { maxBuffer: 1 << 26 })])
}

const ms = (f) => { const t = performance.now(); f(); return performance.now() - t }
const best = (n, f) => { let b = Infinity; for (let i = 0; i < n; i++) b = Math.min(b, f()); return b }

console.log('\nprogram          bytes   module  translate  instantiate  | replay: interpreted  compiled')
let same = 0
const sums = []
for (const [set, name, file] of sets) {
  const g = await newEngine()
  const { e } = g
  const kind = NAMES.indexOf(name)
  const f = g.put(file)
  const t = g.put(fixture(set + '_' + name + '.trace'))
  const h = e.qb_load(kind, 0, ...f)
  // Every system call visible: numbers, arguments, results and memory, against C's.
  const calls = e.qb_replay(h, ...t, 1, 1)
  check(calls > 2000, set + ' ' + name + ' interpreted ' + calls)
  const base = e.qb_compile(h, ...f, 3)
  check(base !== 0, set + ' ' + name + ' does not compile: ' + g.taken)
  if (!base) continue
  e.qb_restart(h, ...f)
  e.qb_use(h, g.programs.addNow(g.taken, base))
  const seen = e.qb_replay(h, ...t, 1, 1)
  check(seen === calls, set + ' ' + name + ' compiled ' + seen + ', interpreted ' + calls)
  // The shared calls inside the module: numbers, results and memory.
  const translate = best(3, () => ms(() => e.qb_compile(h, ...f, kind)))
  const bytes = g.taken
  let handle
  const instantiate = best(3, () => ms(() => { handle = g.programs.addNow(bytes, base) }))
  e.qb_restart(h, ...f)
  e.qb_use(h, handle)
  const inside = e.qb_replay(h, ...t, 1, 0)
  check(inside > 0 && inside <= calls, set + ' ' + name + ' with shared calls inside ' + inside)
  sums.push(`${set}_${name} ${BigInt.asUintN(64, e.qb_compile_sum(h, ...f, kind)).toString(16)}`)
  const time = (x) => best(5, () => { e.qb_restart(h, ...f); e.qb_use(h, x); return ms(() => check(e.qb_replay(h, ...t, 0, 0) > 0, set + ' ' + name + ' timed')) })
  const slow = time(0), fast = time(handle)
  if (seen === calls && inside > 0) same++
  console.log((set + ' ' + name).padEnd(13), String(file.length).padStart(8), String(bytes.length).padStart(8), translate.toFixed(1).padStart(7) + ' ms', instantiate.toFixed(1).padStart(9) + ' ms ', ' |', slow.toFixed(2).padStart(14) + ' ms', fast.toFixed(2).padStart(8) + ' ms', (slow / fast).toFixed(1).padStart(5) + 'x')
}
// The native build must make the same modules as these, which ran: compile_tests.blood compares.
const known = join(here, 'sums.txt')
if (process.env.UPDATE && !failed) writeFileSync(known, sums.join('\n') + '\n')
check(readFileSync(known, 'utf8') === sums.join('\n') + '\n', 'the modules differ from sums.txt; UPDATE=1 rewrites it')
console.log(same + ' of ' + sets.length + ' modules match C when compiled')

{
  const g = await newEngine()
  let ok = 0
  for (const [qvm, trace, round] of [['synth1', 'synth1', 0], ['synth2', 'synth2', 0], ['synth2', 'synth_round', 1]]) {
    const f = g.put(fixture(qvm + '.qvm')), t = g.put(fixture(trace + '.trace'))
    const h = g.e.qb_load(3, round, ...f)
    const base = g.e.qb_compile(h, ...f, 3)
    check(base !== 0, trace + ' does not compile: ' + g.taken)
    if (!base) continue
    g.e.qb_use(h, g.programs.addNow(g.taken, base))
    const calls = g.e.qb_replay(h, ...t, 1, 1)
    check(calls > 2000, trace + ' compiled ' + calls)
    if (calls > 2000) ok++
  }
  console.log(ok + ' of 3 traces of the generated opcode program match C')
}

// Runs a program both ways in step. `script` may answer, nest or abandon.
function compare(g, file, what, { args = [[1, 2, 3]], module = 3, limit = 400, nest = false, corrupt = false } = {}) {
  const f = g.put(file)
  const hs = [0, 1].map(() => g.e.qb_load(module, 0, ...f))
  if (!hs[0]) return 'refused'
  const base = g.e.qb_compile(hs[1], ...f, module)
  if (!base) { for (const h of hs) g.e.qb_free(h); return 'not compiled: ' + g.taken }
  const handle = g.programs.addNow(g.taken, base)
  g.e.qb_use(hs[1], handle)
  let last = ''
  const map = g.put(Buffer.from('0 0 program'))
  const both = (fn) => {
    const [a, b] = hs.map((h) => String(fn(h)))
    if (a !== b) throw new Error(what + ': interpreted ' + a + ', compiled ' + b + '; at ' + hs.map((h) => g.text(h, map).split('\n')[0]))
    return a
  }
  try {
    for (const a of args) {
      for (const h of hs) g.e.qb_call(h, ...a)
      let depth = 1
      for (let n = 0; depth > 0; n++) {
        last = both((h) => { const r = g.e.qb_run(h); return (r >> 32n) + ':' + BigInt.asIntN(32, r) })
        both((h) => g.e.qb_sum(h))
        if (n > limit) { both((h) => g.e.qb_restart(h, ...f)); break }
        if (last.startsWith('0:')) {
          both((h) => [0, 1, 2, 3].map((i) => g.e.qb_arg(h, i)))
          // The interpreter keeps return addresses of its own; compiled code only has the program's.
          if (!corrupt) both((h) => g.text(h, map).split('\n')[0])
          if (nest && n % 3 === 1 && depth < 5) { for (const h of hs) g.e.qb_call(h, n, 2, 3); depth++ }
          else for (const h of hs) g.e.qb_answer(h, n * 7 - 3)
        } else if (last.startsWith('1:')) {
          depth--
          if (depth) for (const h of hs) g.e.qb_answer(h, n)
        } else {
          both((h) => { g.e.qb_call(h, 0, 0, 0); return g.e.qb_run(h) })
          both((h) => g.e.qb_restart(h, ...f))
          break
        }
      }
    }
  } finally {
    for (const h of hs) g.e.qb_free(h)
    g.programs.release(handle)
  }
  return last
}

{
  const g = await newEngine()
  let ok = 0
  const list = faults()
  for (const { what, file, want, module, limit, corrupt } of list) {
    try {
      const got = compare(g, file, what, { module, limit, corrupt })
      check(got === want, what + ' gave ' + got + ', not ' + want)
      if (got === want) ok++
    } catch (e) { check(false, e.message) }
  }
  console.log(ok + ' of ' + list.length + ' programs that go wrong do so the same way')
}

{
  // Nested calls, a system call that never returns, and changing over, on the stock game.
  const g = await newEngine()
  const { e } = g
  const [, , file] = sets[0]
  const f = g.put(file), t = g.put(fixture('q3_qagame.trace')), map = g.put(fixture('q3_qagame.map'))
  const h = e.qb_load(0, 0, ...f)
  const base = e.qb_compile(h, ...f, 3)
  const handle = await g.programs.add(g.taken, base)
  check(g.text(h, map).includes('m : interpreted'), 'vminfo before')
  // Begin interpreted; the switch waits for the next call.
  e.qb_call(h, 0, 0, 1)
  check(e.qb_run(h) >> 32n === 0n, 'a first system call')
  e.qb_use(h, handle)
  check(g.text(h, [0, 0]).includes('m : compiled on load'), 'vminfo after')
  e.qb_answer(h, 0)
  check(e.qb_run(h) >> 32n === 0n, 'an interpreted call goes on after the switch')
  // Compiled calls nested in it and each other, all abandoned in the middle.
  for (let i = 0; i < 6; i++) { e.qb_call(h, 0, i, 1); for (let k = 0; k <= i; k++) { check(e.qb_run(h) >> 32n === 0n, 'nested ' + i); e.qb_answer(h, 0) } }
  check(e.qb_run_interpreted(h) === 7, 'the interpreter refuses a compiled call')
  e.qb_restart(h, ...f)
  check(e.qb_replay(h, ...t, 1, 1) > 2000, 'the trace after an abandoned call')
  e.memory.grow(16)
  e.qb_restart(h, ...f)
  check(e.qb_replay(h, ...t, 1, 1) > 2000, 'the trace after memory grew')
  const other = e.qb_load(3, 0, ...f)
  e.qb_use(other, handle)
  e.qb_call(other, 0, 0, 1)
  let threw = false
  try { e.qb_run(other) } catch { threw = true }
  const bytes = g.taken
  check(e.qb_compile(h, ...f, 0) === base, 'the address stays')
  const now = g.programs.imports.js_vm_add(...g.put(g.taken), base)
  e.qb_restart(h, ...f)
  e.qb_use(h, now)
  check(e.qb_replay(h, ...t, 1, 0) > 500, 'compiled at once')
  check(g.programs.imports.js_vm_add(...g.put(bytes.subarray(1)), base) === 0, 'a bad module is refused')
  g.programs.imports.js_vm_release(now)
  check(threw, 'a module refuses another program\'s memory')
  console.log('nesting, abandoning, switching and memory growth: ' + (failed ? 'see above' : 'ok'))
}

{
  const seconds = Number(process.argv[2] ?? 10)
  let g = await newEngine()
  const ends = {}, bent = {}
  let n = 0
  for (const until = performance.now() + seconds * 1000; performance.now() < until; n++) {
    if (n % 500 === 499) g = await newEngine()
    // Every third has a few bytes of its code changed. Those may never end, so they are only compiled.
    const file = randomProgram(n)
    if (n % 3 === 2) for (let k = 0; k <= n % 4; k++) file[36 + (Math.imul(n + k, 2654435761) >>> 0) % file.readUInt32LE(12)] = Math.imul(n * 7 + k, 40503) >>> 8 & 63
    if (n % 3 === 2) {
      const f = g.put(file), h = g.e.qb_load(3, 0, ...f)
      const base = h && g.e.qb_compile(h, ...f, 3)
      const kind = !h ? 'refused' : !base ? 'not compiled' : WebAssembly.validate(g.taken) ? 'valid' : 'INVALID'
      if (h) g.e.qb_free(h)
      check(kind !== 'INVALID', 'damaged program ' + n + ' compiles to an invalid module')
      bent[kind] = (bent[kind] ?? 0) + 1
      continue
    }
    try {
      const end = compare(g, file, 'random program ' + n, { args: [[1, 2, 3], [n, -5, 100]], nest: n % 2 === 1 })
      const kind = /^\d/.test(end) ? ['system call', 'returned', 'stack overflow', 'stack corrupt', 'bad jump', 'divide by zero', 'bad copy', 'bad address'][end[0]] : end
      ends[kind] = (ends[kind] ?? 0) + 1
    } catch (e) { check(false, e.message); if (failed > 5) break }
  }
  console.log(n + ' random programs; those that ran did so the same both ways and ended with ' + JSON.stringify(ends) + ', damaged ones: ' + JSON.stringify(bent))
}
if (failed) { console.log(failed + ' FAILED'); process.exitCode = 1 }
