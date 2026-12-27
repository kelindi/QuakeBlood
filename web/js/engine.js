// Loads quake.wasm and talks to it: calls in, the js_* functions it calls out to, strings and traps.
//
//   const engine = await loadEngine('quake.wasm', { game: 'baseq3', onSay(what, bytes) {}, imports: e => ({ js_... }) });
//   engine.call('qb_video', width, height, ...)     the engine's handle goes in front by itself
//
// Strings and typed arrays given to call() are copied into WebAssembly memory for the length of the call.
// The engine is one value that a call holds until it returns, so nothing the engine calls may call it back.
// imports(exports, later) gets a function for that: later(work) runs work right after the call.
//
// "bytes" in onSay is a view of that memory: use it or copy it before returning.

// SAY_* in web/page.blood
export const SAY = {
  PRINT: 0, FATAL: 1, PROGRAM: 2, DEFINES: 3, TARGET_IMAGES: 4, TARGET_BUFFERS: 5, MAPS: 6, VALUE: 7,
  FORGET: 8, QUIT: 9, VIDEO: 11,
};

// ASK_* there
export const ASK = { RESOLVE: 1, FETCH: 2, GAME: 5, SAVE: 6, REMOVE: 7, GIVE: 8, LIST_ADDED: 9, REMOVE_ADDED: 10 };
// FRAME_* in web/game_exports.blood, beside the four bits that say who takes the keys
export const FRAME = { RECORDS_VOICE: 0x100, CONNECTED: 0x200, RECORDS_VIDEO: 0x400 };

const encoder = new TextEncoder(), decoder = new TextDecoder();
export const textOf = bytes => decoder.decode(bytes);
// Quake's text has one byte for each character.
export const latinOf = bytes => { let s = ''; for (const b of bytes) s += String.fromCharCode(b); return s; };

export class EngineTrap extends Error {}

export async function loadEngine(source, hooks) {
  let e, handle, dead = null, value = '', inside = false, emptying = false;
  const later = [];
  const view = (at, length) => new Uint8Array(e.memory.buffer, at >>> 0, length >>> 0);
  const env = {
    js_say(what, at, length) {
      const bytes = view(at, length);
      if (what === SAY.VALUE) value = latinOf(bytes); else hooks.onSay(what, bytes);
    },
    ...hooks.imports?.(() => e, work => later.push(work)),
  };
  const response = source instanceof Uint8Array ? null : await fetch(source);
  if (response && !response.ok) throw new Error('Cannot load ' + source + ': ' + response.status);
  const module = await WebAssembly.compile(source instanceof Uint8Array ? source : await response.arrayBuffer());
  const missing = WebAssembly.Module.imports(module).filter(i => i.kind === 'function' && !(i.name in env));
  if (missing.length) throw new Error('The page lacks functions the engine calls: ' + missing.map(i => i.name).join(', '));
  e = (await WebAssembly.instantiate(module, { env })).exports;
  e.__wasm_call_ctors?.();

  // Where the last trap happened: { kind, expression, function name or number, name length }.
  function trapText(error) {
    const at = e.__blood_last_trap_ptr() >>> 0, [kind, expression, fn, length] = new Uint32Array(e.memory.buffer, at, 4);
    const where = length ? decoder.decode(view(fn, length)) : '#' + fn;
    return 'The engine stopped: trap ' + kind + ' in ' + where + ', expression ' + expression + '\n' + (error.stack ?? error);
  }

  function raw(name, args) {
    if (dead) throw dead;
    if (inside) throw new Error(name + ' was called while the engine was busy');
    const held = [], words = [];
    for (const a of args) {
      if (typeof a === 'string' || ArrayBuffer.isView(a)) {
        const bytes = typeof a === 'string' ? encoder.encode(a) : new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
        const at = e.blood_alloc(bytes.length || 1, 16) >>> 0;
        if (!at) throw new Error('Out of memory for ' + bytes.length + ' bytes');
        view(at, bytes.length).set(bytes);
        held.push([at, bytes.length || 1]);
        words.push(at, typeof a === 'string' ? bytes.length : a.length);
      } else words.push(a);
    }
    let answer;
    inside = true;
    try {
      answer = e[name](...words);
    } catch (error) {
      // The engine's state is half changed, also when a function of the page threw: nothing may call it again.
      dead = error instanceof WebAssembly.RuntimeError ? new EngineTrap(trapText(error)) : error;
      throw dead;
    } finally {
      inside = false;
      if (!dead) for (const [at, length] of held) e.blood_free(at, length);
    }
    // work may call the engine itself; what waits behind it must not start in its middle
    if (!emptying) {
      emptying = true;
      try { while (later.length) later.shift()(); } finally { emptying = false; }
    }
    return answer;
  }

  handle = raw('qb_new', [hooks.game ?? 'baseq3']);
  if (!handle) throw new Error('The engine would not start');
  return {
    exports: e, view,
    get memory() { return e.memory.buffer; },
    get dead() { return dead; },
    call: (name, ...args) => raw(name, [handle, ...args]),
    // The text of a console variable.
    cvar: name => { raw('qb_get', [handle, name]); return value; },
  };
}
