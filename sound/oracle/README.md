# C reference for the sound package

`base_oracle.c` runs a scenario through the engine's own `snd_dma.c`, `snd_mix.c` and `snd_mem.c`; `al_oracle.c` runs one through `snd_openal.c` on a small OpenAL written from Emscripten's `libopenal.js` and the Web Audio specification. `sound/scenario_tests.blood` runs the same scenarios and must print the same lines.

```sh
node sound/oracle/make_scenarios.mjs GAME_DIR          # writes *.txt
sh sound/oracle/build.sh ENGINE_DIR GAME_DIR           # writes *.out
```

`ENGINE_DIR` is `eliminate-pro/engine`, `GAME_DIR` is `eliminate-pro/gamedata/baseq3`. Neither is written to. `KEEP=DIR` keeps the two programs.

Output lines:

- `u START END HASH PEAK s STATE` (base): the block mixed by one update, a hash of its samples and a hash of the `dump` lines. Equality is exact.
- `u END STATE @ L R ...` (OpenAL): mean volume left and right and six samples. Numbers after `@` are compared within 0.0005, since C mixes in double here.
- `c`, `l`, `a` (`dump`): channels, loop channels and OpenAL sources with their volumes, positions and so on.

Changes made to the copied C files, all in `build.sh`: include guards, the browser build's 128-source limit on macOS, and zeroed sound memory so that reads past the end of a sound repeat.
