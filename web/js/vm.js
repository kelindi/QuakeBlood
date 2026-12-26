// The host's side of compiled game programs (vm/compiled.blood): turns the bytes that Vm.compile makes
// into WebAssembly instances that work on the engine's own memory, and runs them when the engine asks.
//
//   const programs = createPrograms()
//   const engine = await WebAssembly.instantiate(module, { env: { ...programs.imports, ... } })
//   programs.attach(engine.exports)
//   const handle = await programs.add(bytes, base)     // or addNow, which blocks
//
// The engine must export its memory and the maths the interpreter uses, as qb_sin, qb_cos, qb_atan2 and
// qb_acos (f64 to f64), so that both ways of running a program give the same bits.

const DONE_OR_SYSCALL = 1
const TRAP = 2
const NO_STACK = 3

export function createPrograms() {
  let engine = null
  const programs = new Map()
  let next = 1

  const instanceImports = () => ({
    engine: {
      memory: engine.memory,
      sin: engine.qb_sin, cos: engine.qb_cos, atan2: engine.qb_atan2, acos: engine.qb_acos,
    },
  })

  const keep = (instance, base) => {
    programs.set(next, { run: instance.exports.run, base })
    return next++
  }

  const self = {
    // For the engine's import object. Slices arrive as an address and a length.
    imports: {
      // Where a slice is, which Blood code can't ask. For Vm.compile's `base`.
      js_vm_address: (at) => at,
      // vm.Native.enter
      js_vm_enter(handle, at) {
        const program = programs.get(handle)
        if (!program) throw new Error(`no compiled program ${handle}`)
        if (program.base !== at >>> 0) throw new Error('a compiled program was given to another Vm')
        try {
          const status = program.run()
          if (status >>> 0 > DONE_OR_SYSCALL) throw new Error(`compiled program returned ${status}`)
          return status
        } catch (e) {
          if (e instanceof WebAssembly.RuntimeError) return TRAP
          // The stack: a RangeError in Chrome and Safari, an InternalError in Firefox.
          if (e instanceof RangeError || e?.name === 'InternalError') return NO_STACK
          throw e
        }
      },
      // Compiles at once and returns the handle, or 0 if the browser refuses.
      js_vm_add(at, length, base) {
        try {
          return self.addNow(new Uint8Array(engine.memory.buffer, at >>> 0, length >>> 0).slice(), base)
        } catch (e) {
          if (e instanceof WebAssembly.CompileError || e instanceof RangeError) return 0
          throw e
        }
      },
      js_vm_release: (handle) => { programs.delete(handle) },
    },
    attach(exports) { engine = exports },
    // Compiles without blocking. `bytes` must be a copy, not a view of the engine's memory.
    async add(bytes, base) {
      const module = await WebAssembly.compile(bytes)
      return keep(await WebAssembly.instantiate(module, instanceImports()), base >>> 0)
    },
    addNow(bytes, base) {
      return keep(new WebAssembly.Instance(new WebAssembly.Module(bytes), instanceImports()), base >>> 0)
    },
    release(handle) { programs.delete(handle) },
    get count() { return programs.size },
  }
  return self
}
