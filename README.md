# quake-blood

The Quake 3 engine rewritten in [Blood](https://blood-lang.org/), for the browser, with a native dedicated server. The reference is ioquake3. It runs unmodified Quake 3 game programs (`qagame`, `cgame` and `ui` `.qvm` files).

To build it you need Blood 0.0.19 and Clang; the browser module also needs Emscripten's `clang` and `wasm-ld` (activate emsdk, or set `QB_EMSDK`).

It holds no game data. You need the `.pk3` files of a Quake 3 game, such as [OpenArena](https://openarena.ws/).

## Play

```sh
blood pkg fetch                                   # once, in a fresh copy
source tools/env.sh
zsh web/build.sh                                  # builds out/quake.wasm
node web/serve.mjs --game baseoa=PATH/TO/baseoa   # then open http://127.0.0.1:8960/
```

- `?args=` takes a command line, for example `?args=%2Bmap+oa_dm3+%2Baddbot+sarge+2`.
- `?connect=HOST:PORT` joins a server. The port is the server's `net_wsPort`.
- `/viewer.html` flies through maps.

## Host a server

```sh
blood pkg fetch   # once, in a fresh copy
blood build host -o out/quake-ded
./out/quake-ded +set dedicated 1 +set net_wsPort 27961 +set fs_basepath PATH/TO/openarena +set com_basegame baseoa +map oa_dm3
```

`net_wsPort` is off by default. Browsers can only join when it is set.

## Test

```sh
blood check
blood test server --timeout 600   # one package; names are in workspace.blood
node web/test/play.mjs --game baseoa=PATH/TO/baseoa --out SHOTS wait:5 shot:game
```

Most tests compare results with recordings made by the original C code, kept in each package's `fixtures` folder.

Many tests also read files that are not in this repository. Put them in `.reference`, which git ignores:

| Folder | What |
|---|---|
| `.reference/ioq3` | the ioquake3 sources, upstream commit 2d3151f |
| `.reference/build/Release` | a Release build of them, with `baseq3/vm` and `missionpack/vm` |
| `.reference/openarena/data/openarena-0.8.8` | OpenArena 0.8.8, unpacked |
| `.reference/sample/baseq3` | loose files of a mod that is not public; the few tests that read them fail without it |

Then run `sh aas/oracle/unpack.sh` once. Without these files, the tests that need them fail with `IoError`.

## Read next

- `ARCHITECTURE.md`: the design.
- `PORTING.md`: each part of the C engine, where it went, and what is missing or untested.
- `AGENTS.md`: rules for coding agents.

GPLv2, derived from ioquake3, which comes from the Quake III Arena source code by id Software. See `COPYING.txt`. Quake is a trademark of its owner; this project is not affiliated with id Software or the makers of OpenArena.
