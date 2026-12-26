# C reference for the sound package

Three programs run scenarios through ioquake3's own code. `sound/scenario_tests.blood` and `sound/voip_tests.blood` run the same scenarios and must print the same lines.

- `base_oracle.c`: `snd_dma.c`, `snd_mix.c`, `snd_mem.c`, `snd_adpcm.c` and `snd_wavelet.c`.
- `al_oracle.c`: `snd_openal.c` on a small OpenAL written from Emscripten's `libopenal.js` and the Web Audio specification.
- `voip_oracle.c`: the voice chat code of the client and the server, with `msg.c` and a made-up codec.

```sh
unzip OPENARENA/baseoa/pak0.pk3 'sound/*' -d GAME_DIR   # the sample sounds
node sound/oracle/make_scenarios.mjs GAME_DIR           # writes *.txt
sh sound/oracle/build.sh ENGINE_DIR GAME_DIR            # writes *.out
```

`OPENARENA` is `q.OPENARENA` and `ENGINE_DIR` is the checkout that `q.C_SOURCE` is in. Neither is written to. `KEEP=DIR` keeps the three programs.

Output lines of the first two:

- `p TEXT`: what the engine printed on the console.
- `u START END HASH PEAK s STATE` (base): the block mixed by one update, a hash of its samples and a hash of the `dump` lines. Equality is exact.
- `u END STATE @ L R ...` (OpenAL): mean volume left and right and six samples. Numbers after `@` are compared within 0.0005, since C mixes in double here.
- `c`, `l`, `a` (`dump`): channels, loop channels and OpenAL sources with their volumes, positions and so on.

Changes made to the copied C files, all in `build.sh`:

- include guards, and the 128-source limit on macOS that all other systems have;
- sound memory is cleared when it is handed out, so that reads past the end of a sound repeat;
- `S_Base_RegisterSound` and `S_LoadSound` can use the compression methods that are switched off in them, when a scenario says `compress`. The wavelet threshold is 16 blocks instead of 6400.

Things C does that a scenario must stay away from: registering more than `com_soundMegs` holds within one millisecond (it waits for the clock), and ending a video while sounds play (time goes back, and it reads in front of the samples).
