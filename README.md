# QuakeBlood

The Quake 3 engine, rewritten in [Blood](https://blood-lang.org/) and running in your browser.

![Firing the lightning gun in OpenArena, running on QuakeBlood](docs/play.jpg)

QuakeBlood is a port of [ioquake3](https://ioquake3.org/), the community version of the Quake 3 engine. It loads the original file formats and runs Quake 3 game programs without changing them, so existing maps, mods and bots should work. A native server for macOS and Linux is included.

"Blood" is the programming language. This is not a remake of the 1997 game *Blood*.

## What works

- **Playing:** single player, bots, every OpenArena game mode, demos, menus, the console and saved settings
- **Online:** a native server that browsers join over WebSocket, with chat, voice chat and automatic map downloads
- **Graphics:** the OpenGL 2 renderer of ioquake3, on WebGL 2
- **Controls:** keyboard and mouse, controllers, and touch buttons on phones
- **Browsers:** Chrome, Firefox and Safari

The engine is about 79,000 lines of Blood, plus 17,000 lines of tests. About 5,000 lines of JavaScript connect it to the browser, and half of those are the renderer's original shaders.

## Does it match the original?

That is the goal, down to the quirks. The original C code was run to record what it does, and most of the 360 tests check this port against those recordings. All 72 maps in OpenArena were also compared by picture. Here is one, with ioquake3 on the left and QuakeBlood on the right:

![The same view of oa_dm4 in ioquake3 and in QuakeBlood](docs/compare.jpg)

## Play it

QuakeBlood is only the engine, so you also need the `.pk3` files of a Quake 3 game. [OpenArena](https://openarena.ws/) is free, and it is what this project is tested with (version 0.8.8).

You need:

- [Blood](https://blood-lang.org/) 0.0.19
- Clang 16 or newer
- [Emscripten](https://emscripten.org/), activated so that `EMSDK` is set. Only its `clang` and `wasm-ld` are used.
- Node.js

```sh
git clone https://github.com/kelindi/QuakeBlood.git
cd QuakeBlood
source tools/env.sh
blood pkg fetch
mkdir -p out
zsh web/build.sh
node web/serve.mjs --game baseoa=/path/to/openarena/baseoa
```

Then open <http://127.0.0.1:8960/>.

To skip the menus, put console commands in the address. This starts a match against one bot:

```
http://127.0.0.1:8960/?args=%2Bmap+oa_dm1+%2Baddbot+sarge+2
```

Press `` ` `` for the console and Escape for the menu. There is also a map viewer at `/viewer.html`.

![Three OpenArena maps: ce1m7, pul1ctf and oa_shine](docs/maps.jpg)

## Host a server

```sh
blood build host -o out/quake-ded
./out/quake-ded +set dedicated 1 +set net_wsPort 27961 \
  +set fs_basepath /path/to/openarena +set com_basegame baseoa +map oa_dm3
```

Players join by adding `?connect=HOST:27961` to the page's address. `net_wsPort` is off by default, and browsers can't join without it.

If the page is served over `https`, browsers only allow secure connections. Put a TLS proxy in front of the server and use `?connect=wss://...`.

## Known gaps

- Controllers and phones have only been tested in simulation, and voice chat only with a made-up microphone.
- It has not been tested against a public server list.
- Browsers can't use UDP, so the page can't join ordinary Quake 3 servers. The server has to offer WebSocket, as this one does.
- Light flares fade a frame or two late.
- Sound can drop out briefly while a map loads.

[PORTING.md](PORTING.md) goes through the C engine file by file, with what was left out and what is untested.

## Work on it

```sh
blood check
blood test server --timeout 600   # one package; workspace.blood lists them all
```

Many tests read files that are too big or not ours to include. Put them in `.reference`, which git ignores:

| Folder | Contents |
|---|---|
| `.reference/ioq3` | the ioquake3 sources, at commit 2d3151f |
| `.reference/build/Release` | a Release build of those sources, with `baseq3/vm` and `missionpack/vm` |
| `.reference/openarena/data/openarena-0.8.8` | OpenArena 0.8.8, unpacked |

Then run `sh aas/oracle/unpack.sh` once. Without these files, the tests that need them fail with `IoError`.

- [ARCHITECTURE.md](ARCHITECTURE.md) explains the design and what each package does.
- [AGENTS.md](AGENTS.md) has the rules for coding agents.

## Credits and license

QuakeBlood is licensed under the [GPL, version 2](COPYING.txt). It is derived from ioquake3, which is based on the Quake III Arena source code that id Software released. The game shown in the pictures is OpenArena, also under the GPL, by the OpenArena contributors.

Quake is a trademark of its owner. This project is not affiliated with or endorsed by id Software, ioquake3 or OpenArena.
