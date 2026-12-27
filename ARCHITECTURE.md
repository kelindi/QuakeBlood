# QuakeBlood

A port of the Quake 3 engine (ioquake3) to Blood, running in the browser as WebAssembly. Derived from GPLv2 code, so it is GPLv2 (`COPYING.txt`).

**Goal:** a complete, general-purpose Quake 3 engine. It loads standard Quake III Arena, Team Arena and mod content (pk3, bsp, md3, mdr, iqm, shader, aas) and runs standard compiled game modules (`qagame.qvm`, `cgame.qvm`, `ui.qvm`) unmodified. It belongs to no particular game.

**Reference:** unmodified ioquake3 at `q.C_SOURCE` (upstream commit 2d3151f) is the specification. Match its behaviour exactly, including quirks that mods rely on. Built copies, including the native client and `ioq3ded`, are in `.reference/build/Release`.

**No game-specific behaviour.** Where a mod could reasonably need different limits (for example 32 weapons instead of 16), put the number in one settings struct whose defaults are stock Quake 3, and never name a game in code. A page sets these with `qb_option` before `qb_start` (`Options` in `web/game.blood`): `weapons`, `silent_missing`, `hide_missing_models`. The native server takes `+set com_maxWeapons 32`.

**Playing over the page's own network.** A page may host a match: `qb_packet` gives a datagram to the server if one runs there, otherwise to the client, and `qb_gone` drops the player at an address the page has lost.

## Packages

| Package | Ports | Notes |
|---|---|---|
| `q` | q_math, q_shared, cvar, cmd, msg, huffman, net_chan | shared basics; depends on nothing |
| `assets` | files.c, unzip, image loaders, wav/ogg | bytes in, decoded data out; no host file access |
| `vm` | vm.c, vm_interpreted.c | QVM loader and interpreter |
| `cm` | cm_load, cm_trace, cm_patch, cm_test, cm_polylib | collision and visibility |
| `aas` | be_aas_* | bot navigation data |
| `bot` | be_ai_*, be_ea, l_script, l_precomp, l_struct | bot decisions |
| `render` | tr_shader, tr_shade*, tr_image, tr_cmds, tr_font | materials and draw list; `web/js/gl.js` is its WebGL2 back end |
| `world` | tr_bsp, tr_world, tr_curve, tr_model, tr_mesh, tr_main, tr_scene, tr_light, tr_marks, tr_sky, tr_surface | scene to surfaces |
| `sound` | snd_dma, snd_mix, snd_mem | mixes to PCM; `web/js/audio.js` plays it |
| `web` | sys, sdl, client, server glue | exports and browser host |

| Package | Ports | Notes |
|---|---|---|
| `server` | sv_*, common.c, the engine side of botlib | runs qagame; no browser code, so it can also be a native dedicated server |
| `client` | cl_*, cl_cin, cl_avi | runs cgame and ui; input, console, demos, video |
| `host` | sys_main, sys_unix, con_tty, con_log | native dedicated server; the only package besides `web` that may touch the operating system |

**Test content:** OpenArena at `q.OPENARENA` is the main sample set. Read pk3 files through `assets`, or unpack what you need into the ignored `out/` folder.

## Rules

- **No globals.** Blood has none. Each package exposes one state struct (`cm.Map`, `vm.Vm`, ...) passed as `mut`. The web package keeps the whole engine in one `std.hot` box.
- **VM system calls return, they don't call back.** `Vm.run` returns `.Syscall` when the program makes one; the host does the work, stores the result and calls `run` again. This keeps ownership simple and allows nested calls.
- **No host access** in packages other than `web` and `host`: `caps: []`, no FFI, no Unsafe. Only `web` and `host` have FFI. Tests may read files.
- **f32 everywhere C uses float.** Where C promotes to double, use f64 in the same place. Never reorder float expressions.
- **Integer overflow traps.** Use `@overflow(wrap)` only where C relies on wrapping (hashes, checksums, VM arithmetic, random numbers).
- **No allocation per frame** in hot paths; reuse buffers with `.clear()`.
- Bad file data must return an error (`fails`), not trap.
- Quake axes: X forward, Y left, Z up. Angles in degrees.
- Mark `pub`/`priv` on everything. Doc comments name the C function a function ports.

## Testing

Tests sit beside the code and use OpenArena through `q.OPENARENA`. Where numbers matter, compare against the C engine: compile the relevant C files with Apple clang into a small program under `<package>/oracle/`, have it print results for fixed inputs, commit its output as a fixture, and assert Blood gives the same. Check in the oracle source and how to rebuild it.

Toolchain: `source tools/env.sh`. Native work uses Apple clang (don't set BLOOD_CC); `qb_wasm` builds the browser module.
