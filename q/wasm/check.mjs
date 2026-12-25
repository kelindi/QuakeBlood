// Runs q's comparisons with the C engine as WebAssembly, then times message and variable code.
//   . tools/env.sh && QB_EMSDK=$QB_EMSDK node q/wasm/check.mjs
// The tests are turned into exported functions in a temporary copy of the package. Their
// fixtures arrive in one block of memory: "name size\n" and the bytes, for each.
import { execFileSync } from 'node:child_process'
import { cpSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const source = dirname(here)
const tmp = mkdtempSync(join(tmpdir(), 'q-wasm-'))
const names = []
try {
  mkdirSync(join(tmp, 'q'))
  writeFileSync(join(tmp, 'workspace.blood'), 'Workspace { members: ["q"] }\n')
  writeFileSync(join(tmp, 'q/package.blood'), 'Package {\n    name: "q"\n    caps: []\n    ffi: Ffi { symbols: ["q_*"], common: Link { ld_flags: ["--allow-undefined"] } }\n}\n')
  writeFileSync(join(tmp, 'q/bench.blood'), readFileSync(join(here, 'bench.txt')))
  for (const file of readdirSync(source).filter((f) => f.endsWith('.blood') && f !== 'package.blood')) {
    if (!file.endsWith('_tests.blood')) { cpSync(join(source, file), join(tmp, 'q', file)); continue }
    // the compiler leaves *_tests.blood out of builds
    writeFileSync(join(tmp, 'q', file.replace('_tests', '_check')), asExports(readFileSync(join(source, file), 'utf8')))
  }
  const out = join(tmp, 'q.wasm')
  execFileSync('blood', ['build', 'q', '--target', 'wasm32-unknown-unknown', '--emit', 'cdylib', '-o', out], {
    cwd: tmp, stdio: ['ignore', 'inherit', 'inherit'],
    env: { ...process.env, BLOOD_CC: process.env.QB_EMSDK + '/clang', BLOOD_WASM_LD: process.env.QB_EMSDK + '/wasm-ld' },
  })
  await run(readFileSync(out))
} finally {
  if (process.env.KEEP) console.log(tmp)
  else rmSync(tmp, { recursive: true, force: true })
}

function asExports(text) {
  let t = text
    .replaceAll('provide { std.sys.SystemFs } {', 'if true {')
    .replaceAll(' needs { std.sys.Fs }', '')
    .replaceAll('fails { std.sys.IoError }', 'fails { ComError }')
    .replaceAll('fails { std.sys.IoError, ComError }', 'fails { ComError }')
    .replaceAll(/priv fn (open_fixture|check_layout|check_messages)\(/g, 'priv fn $1(all: [u8], ')
    .replaceAll(/(?<!priv fn )(open_fixture|check_layout|check_messages)\((?=")/g, '$1(all, ')
    .replace('open_fixture(name)', 'open_fixture(all, name)')
    .replaceAll(/std\.sys\.Fs\.read\(("[^"]*")\)\?/g, 'find_fixture(all, $1)')
    .replaceAll('dbg(', 'ignore_text(')
  t = t.replace(/^test "([^"]*)" \{$/gm, (_, name) => {
    const n = names.push(name) - 1
    return '@export("q_t' + n + '")\npub fn t' + n + '(all: [u8]) -> u32 { if (try test_' + n + '(all)).is_ok() { 1 } else { 0 } }\n\npriv fn test_' + n + '(all: [u8]) fails { ComError } {'
  })
  if (t.includes('priv fn open_fixture')) t += [
    '', 'priv fn ignore_text(s: str) { let _ = s.len() }', '',
    'priv fn find_fixture(all: [u8], name: str) -> Vec<u8> {',
    '    let at: u64 = 0',
    '    while at < all.len() {',
    "        let space = all.find_byte(at, all.len(), ' ')",
    "        let line = all.find_byte(at, all.len(), '\\n')",
    '        let end = line + 1 + atoi(all[space + 1..line]).to_u64()',
    '        if all[at..space].eq(name) { return all[line + 1..end].to_vec() }',
    '        at = end', '    }', '    []', '}', '',
  ].join('\n')
  return t
}

async function run(bytes) {
  const module = await WebAssembly.compile(bytes)
  const imports = {}
  for (const i of WebAssembly.Module.imports(module)) (imports[i.module] ??= {})[i.name] = () => { throw new Error('called ' + i.name) }
  console.log('module: ' + bytes.length + ' bytes, imports: ' + (WebAssembly.Module.imports(module).map((i) => i.name).join(', ') || 'none'))
  const { exports: e } = await WebAssembly.instantiate(module, imports)
  e.__wasm_call_ctors?.()
  // every file the tests read, under the name they use
  const data = /GAME_DATA: str = "(.*)"/.exec(readFileSync(join(source, 'paths.blood'), 'utf8'))[1]
  const files = readdirSync(join(source, 'oracle/expected')).map((f) => 'q/oracle/expected/' + f)
  files.push('q/oracle/script.txt', data + '/maps/onrail.bsp')
  const blob = Buffer.concat(files.map((f) => {
    const d = readFileSync(resolve(dirname(source), f))
    return Buffer.concat([Buffer.from(f + ' ' + d.length + '\n'), d])
  }))
  const p = e.blood_alloc(blob.length, 16) >>> 0
  new Uint8Array(e.memory.buffer).set(blob, p)
  let failed = 0
  names.forEach((name, i) => {
    let ok = 0
    let why = ''
    try { ok = e['q_t' + i](p, blob.length) } catch (x) { why = ' ' + x.message }
    if (ok !== 1) { failed++; console.log('FAILED ' + name + why) }
  })
  console.log(names.length - failed + ' of ' + names.length + ' tests passed as WebAssembly')
  const labels = ['write entity, 11 fields changed', 'read the same', 'write entity, unchanged', 'write player, 9 values changed', 'read the same',
    'write user command', 'variable by name, of 600', 'set variable', 'update game copy, unchanged', 'set and update game copy', 'send and receive 1200 bytes']
  labels.forEach((label, kind) => {
    const count = 200000
    e.q_bench(kind, count / 10)
    let best = Infinity
    for (let i = 0; i < 5; i++) {
      const from = performance.now()
      if (e.q_bench(kind, count) >>> 0 === 0xffffffff) throw new Error(label)
      best = Math.min(best, performance.now() - from)
    }
    console.log(label.padEnd(34) + (best / count * 1e6).toFixed(0).padStart(6) + ' ns')
  })
  if (failed) process.exitCode = 1
}
