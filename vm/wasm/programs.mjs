// Small .qvm files for check.mjs: ones that fault, and random ones.

const NAMES = ('UNDEF IGNORE BREAK ENTER LEAVE CALL PUSH POP CONST LOCAL JUMP EQ NE LTI LEI GTI GEI LTU LEU GTU GEU EQF NEF LTF LEF GTF GEF ' +
  'LOAD1 LOAD2 LOAD4 STORE1 STORE2 STORE4 ARG BLOCK_COPY SEX8 SEX16 NEGI ADD SUB DIVI DIVU MODI MODU MULI MULU BAND BOR BXOR BCOM LSH RSHI RSHU ' +
  'NEGF ADDF SUBF DIVF MULF CVIF CVFI').split(' ')
const OP = Object.fromEntries(NAMES.map((n, i) => [n, i]))
const wide = (op) => ['ENTER', 'LEAVE', 'CONST', 'LOCAL', 'BLOCK_COPY'].includes(op) || (OP[op] >= OP.EQ && OP[op] <= OP.GEF)

/** ops: ['CONST', 5], or 'name:' for a label; an operand may name a label. table: labels for the jump table. */
export function assemble(ops, { data = [], table = [], bss = 0x20000 } = {}) {
  const labels = {}
  let count = 0
  for (const o of ops) if (typeof o === 'string') labels[o.slice(0, -1)] = count; else count++
  const value = (v) => typeof v === 'string' ? labels[v] : v
  const code = []
  for (const o of ops) {
    if (typeof o === 'string') continue
    const [op, arg = 0] = o
    if (OP[op] === undefined) throw new Error(op)
    code.push(OP[op])
    if (op === 'ARG') code.push(arg)
    else if (wide(op)) { const b = Buffer.alloc(4); b.writeInt32LE(value(arg) | 0); code.push(...b) }
  }
  while (code.length % 4) code.push(0)
  const words = (list) => { const b = Buffer.alloc(list.length * 4); list.forEach((v, i) => b.writeInt32LE(value(v) | 0, i * 4)); return b }
  const d = words(data), t = words(table)
  return Buffer.concat([words([0x12721445, count, 36, code.length, 36 + code.length, d.length, 0, bss, t.length]), Buffer.from(code), d, t])
}

const syscall = (n, ...args) => [...args.flatMap((a, i) => [a, ['ARG', 8 + i * 4]]), ['CONST', -1 - n], ['CALL']]

export function faults() {
  const main = (...ops) => [['ENTER', 64], ...ops, ['PUSH'], ['LEAVE', 64]]
  const helper = (...ops) => ['f:', ['ENTER', 32], ...ops, ['PUSH'], ['LEAVE', 32]]
  const call = [['CONST', 'f'], ['CALL'], ['POP']]
  const list = [
    ['returns', '1:7', [['ENTER', 16], ['CONST', 7], ['LEAVE', 16]]],
    ['recursion without end', '2:0', [...main(...call), ...helper(...call)]],
    ['recursion without end through system calls', '2:0', [...main(...call), ...helper(['LOCAL', 0], ['LOAD4'], ['CONST', 1], ['EQ', 'on'], ...syscall(3), ['POP'], 'on:', ...call)], { deep: true }],
    ['a frame larger than the stack', '2:0', [...main(...call), 'f:', ['ENTER', 0x20000], ['PUSH'], ['LEAVE', 0x20000]]],
    ['a frame of negative size', '2:0', [...main(...call), 'f:', ['ENTER', -4096], ['PUSH'], ['LEAVE', -4096]]],
    ['return address overwritten', '3:0', [...main(...call), ...helper(['LOCAL', 32], ['CONST', 77], ['STORE4'])]],
    ['return address overwritten in a system call', '3:0', [...main(...call), ...helper(['LOCAL', 32], ['CONST', 77], ['STORE4'], ...syscall(1), ['POP'])], { corrupt: true }],
    ['the host\'s return address overwritten', '3:0', main(['LOCAL', 64], ['CONST', 5], ['STORE4'])],
    ['call to nowhere', '4:0', main(['CONST', 0], ['LOAD4'], ['CALL'], ['POP']), { data: [99999] }],
    ['call into a function', '4:0', main(['CONST', 0], ['LOAD4'], ['CALL'], ['POP']), { data: [2] }],
    ['jump to nowhere', '4:0', main(['CONST', 0], ['LOAD4'], ['JUMP'], 'x:'), { data: [-1], table: ['x'] }],
    ['jump with an empty table', '4:0', main(['CONST', 0], ['LOAD4'], ['JUMP']), { data: [12345] }],
    ['divide by zero', '5:0', main(['LOCAL', 8], ['CONST', 5], ['CONST', 4], ['LOAD4'], ['DIVI'], ['STORE4'])],
    ['divide by constant zero', '5:0', main(['CONST', 5], ['CONST', 0], ['MODU'], ['POP'])],
    ['smallest by -1', '1:0', main(['LOCAL', 8], ['CONST', 0], ['LOAD4'], ['CONST', 4], ['LOAD4'], ['DIVI'], ['STORE4'], ['LOCAL', 12], ['CONST', 0], ['LOAD4'], ['CONST', -1], ['MODI'], ['STORE4']), { data: [-0x80000000, -1] }],
    ['block copy past the end', '6:0', main(['CONST', 0], ['CONST', 0x3fffc], ['BLOCK_COPY', 8])],
    ['block copy to a negative address', '6:0', main(['CONST', -4], ['CONST', 0], ['BLOCK_COPY', 256])],
    ['block copy too long', '6:0', main(['CONST', 0], ['CONST', 0], ['BLOCK_COPY', 0x100000])],
    ['memset out of range', '7:0', main(...syscall(100, ['CONST', 0x3fff0], ['CONST', 1], ['CONST', 64]), ['POP']), { module: 0 }],
    ['memcpy from null', '7:0', main(...syscall(101, ['CONST', 64], ['CONST', 0], ['CONST', 4]), ['POP']), { module: 0 }],
    ['memcpy of nothing', '1:0', main(...syscall(101, ['CONST', 0], ['CONST', 0], ['CONST', 0]), ['POP']), { module: 0 }],
    ['strncpy, short and long', '1:0', main(...syscall(102, ['CONST', 64], ['CONST', 8], ['CONST', 20]), ['POP'], ...syscall(102, ['CONST', 100], ['CONST', 8], ['CONST', 2]), ['POP']), { module: 0, data: [1, 2, 0x64636261, 0x6665] }],
    ['system call with values waiting', '0:3', main(['CONST', 3], ['LOCAL', 0], ...syscall(3), ['STORE4'], ['POP']), { stop: true }],
  ]
  return list.filter((l) => !l[3]?.stop).map(([what, want, ops, o = {}]) => ({ what, want, file: assemble(ops, { data: [0, 0], ...o }), module: o.module ?? 3, limit: o.deep ? 5000 : 400, corrupt: o.corrupt }))
}

/** Functions of random statements that branch to anywhere in themselves, so loops have many entries. */
export function randomProgram(seed) {
  let s = seed * 2654435761 >>> 0
  const rnd = (n) => { s = (s + 0x6d2b79f5) >>> 0; let t = Math.imul(s ^ (s >>> 15), s | 1); t ^= t + Math.imul(t ^ (t >>> 7), t | 61); return ((t ^ (t >>> 14)) >>> 0) % n }
  const pick = (list) => list[rnd(list.length)]
  const functions = 1 + rnd(5)
  const ops = []
  const table = [], data = [-0x80000000, -1, 7, 0x40490fdb, 0x7fc00000, 0x4f000000, 0, 1]
  const DATA = 64
  while (data.length < DATA) data.push(rnd(2) ? rnd(1000) - 500 : rnd(0xffffffff))
  const tables = []
  for (let f = 0; f < functions; f++) {
    const frame = 64 + rnd(4) * 16
    const blocks = 2 + rnd(9)
    const local = () => 32 + rnd((frame - 32) / 4) * 4
    const value = (d) => {
      if (d === 0 || rnd(4) === 0) {
        return pick([
          () => [['CONST', pick([0, 1, -1, 2, 5, 31, 255, 0x3f800000, rnd(0xffffffff) | 0])]],
          () => [['LOCAL', local()], ['LOAD4']],
          () => [['LOCAL', frame + 8 + rnd(3) * 4], ['LOAD4']],
          () => [['CONST', rnd(DATA) * 4 + rnd(4)], [pick(['LOAD1', 'LOAD2'])]],
          () => [['CONST', rnd(DATA) * 4], ['LOAD4']],
        ])()
      }
      return pick([
        () => [...value(d - 1), [pick(['SEX8', 'SEX16', 'NEGI', 'BCOM', 'NEGF', 'CVIF', 'CVFI'])]],
        () => [...value(d - 1), ...value(d - 1), [pick(['ADD', 'SUB', 'MULI', 'MULU', 'BAND', 'BOR', 'BXOR', 'LSH', 'RSHI', 'RSHU'])]],
        () => [...value(d - 1), ...value(d - 1), [pick(['ADD', 'SUB', 'ADD', 'SUB'])]],
        () => [...value(d - 1), ...value(d - 1), ['CONST', 1], ['BOR'], [pick(['DIVI', 'DIVU', 'MODI', 'MODU'])]],
        () => rnd(6) ? value(d - 1) : [...value(d - 1), ...value(d - 1), [pick(['DIVI', 'MODU'])]],
        () => [...value(d - 1), ['CVIF'], ...value(d - 1), ['CVIF'], [pick(['ADDF', 'SUBF', 'MULF'])]],
        () => [...value(d - 1), ['CONST', (DATA - 1) * 4], ['BAND'], [pick(['LOAD1', 'LOAD2', 'LOAD4'])]],
        () => [...value(d - 1), [pick(['LOAD1', 'LOAD2', 'LOAD4'])]],
        () => rnd(3) ? value(d - 1) : call(d - 1),
      ])()
    }
    const call = (d) => {
      const args = []
      for (let i = rnd(4); i > 0; i--) args.push(...value(Math.min(d, 1)), ['ARG', 8 + i * 4 - 4])
      const to = rnd(3) || f + 1 >= functions ? ['CONST', -1 - rnd(90)] : ['CONST', 'f' + (f + 1 + rnd(functions - f - 1))]
      if (rnd(4) === 0) return [...args, to, ['PUSH'], ['ADD'], ['CALL']]
      return [...args, to, ['CALL']]
    }
    const place = () => 'f' + f + 'b' + rnd(blocks)
    ops.push('f' + f + ':', ['ENTER', frame])
    // A count in the frame ends every loop.
    ops.push(['LOCAL', 28], ['CONST', 0], ['STORE4'])
    for (let b = 0; b < blocks; b++) {
      ops.push('f' + f + 'b' + b + ':')
      for (let n = rnd(4); n >= 0; n--) {
        ops.push(...pick([
          () => [['LOCAL', local()], ...value(3), ['STORE4']],
          () => [['LOCAL', local() + rnd(3)], ...value(2), [pick(['STORE1', 'STORE2'])]],
          () => [['CONST', rnd(DATA) * 4], ...value(3), ['STORE4']],
          () => [...value(1), ['CONST', DATA * 4 + rnd(64) * 4], ['BAND'], ...value(2), ['STORE4']],
          () => [...call(2), ['POP']],
          () => [...value(3), ['POP']],
          () => [['CONST', DATA * 4 + rnd(8) * 4], ['CONST', rnd(16) * 4], ['BLOCK_COPY', pick([4, 8, 12, 16, 28, 48, 76, 80, 7, 0])]],
        ])())
      }
      ops.push(['LOCAL', 28], ['LOCAL', 28], ['LOAD4'], ['CONST', 1], ['ADD'], ['STORE4'])
      ops.push(['LOCAL', 28], ['LOAD4'], ['CONST', 12], ['GTI', 'f' + f + 'end'])
      const way = rnd(8)
      if (way < 4) ops.push(...value(2), ...value(2), [pick(['EQ', 'NE', 'LTI', 'LEI', 'GTI', 'GEI', 'LTU', 'LEU', 'GTU', 'GEU', 'EQF', 'NEF', 'LTF', 'LEF', 'GTF', 'GEF']), place()])
      else if (way === 4) ops.push(['CONST', place()], ['JUMP'])
      else if (way === 5) {
        const at = tables.length
        for (let k = 0; k < 4; k++) tables.push(place())
        ops.push(...value(1), ['CONST', 3], ['BAND'], ['CONST', 2], ['LSH'], ['CONST', { at }], ['ADD'], ['LOAD4'], ['JUMP'])
      } else if (way === 6) ops.push(...value(2), ['LEAVE', frame])
    }
    ops.push('f' + f + 'end:', ...value(1), ['LEAVE', frame])
  }
  // Switch tables after everything the program writes to on purpose.
  while (data.length < 256) data.push(rnd(100))
  const start = data.length * 4
  data.push(...tables)
  for (const o of ops) if (typeof o !== 'string' && typeof o[1] === 'object') o[1] = start + o[1].at * 4
  table.push(...tables)
  return assemble(ops, { data, table })
}
