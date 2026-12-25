# quake-blood

A port of the Quake 3 engine (ioquake3) to Blood, running in the browser as WebAssembly. Derived from GPLv2 code, so it is GPLv2 (`COPYING.txt`).

**Goal:** a drop-in engine for Eliminate Pro. It loads the existing pk3/bsp/md3/shader/aas data and runs the existing compiled game files (`qagame.qvm`, `cgame.qvm`, `ui.qvm`) unmodified. The game rules are therefore not ported; the engine underneath them is.

**Reference:** the C source in `q.C_SOURCE` (with Eliminate's local edits; see `git diff` there) is the specification. Match behaviour exactly, including quirks the game relies on. Never modify anything under `eliminate-pro`; another session is working there.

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

Server (`sv_*`) and client (`cl_*`) come in the second wave, on top of these.

## Rules

- **No globals.** Blood has none. Each package exposes one state struct (`cm.Map`, `vm.Vm`, ...) passed as `mut`. The web package keeps the whole engine in one `std.hot` box.
- **VM system calls return, they don't call back.** `Vm.run` returns `.Syscall` when the program makes one; the host does the work, stores the result and calls `run` again. This keeps ownership simple and allows nested calls.
- **No host access** in packages: `caps: []`, no FFI, no Unsafe. Only `web` has FFI. Tests may read files.
- **f32 everywhere C uses float.** Where C promotes to double, use f64 in the same place. Never reorder float expressions.
- **Integer overflow traps.** Use `@overflow(wrap)` only where C relies on wrapping (hashes, checksums, VM arithmetic, random numbers).
- **No allocation per frame** in hot paths; reuse buffers with `.clear()`.
- Bad file data must return an error (`fails`), not trap.
- Quake axes: X forward, Y left, Z up. Angles in degrees.
- Mark `pub`/`priv` on everything. Doc comments name the C function a function ports.

## Testing

Tests sit beside the code and use the real Eliminate files through `q.GAME_DATA`. Where numbers matter, compare against the C engine: compile the relevant C files with Apple clang into a small program under `<package>/oracle/`, have it print results for fixed inputs, commit its output as a fixture, and assert Blood gives the same. Check in the oracle source and how to rebuild it.

Toolchain: `source tools/env.sh`. Native work uses Apple clang (don't set BLOOD_CC); `qb_wasm` builds the browser module.
