# Porting ledger

**Scope: the whole engine.** This is a general Quake 3 engine, not one for a particular game, so every feature is ported whether or not the sample content uses it. "The game has no files like that" is not a reason to skip; it only means the test needs synthetic input or a C oracle.

A row is `done` only when it is on `main`, tested, and has no known gaps. `part` lists what is missing. `wip` is being written. `todo` has not started. `browser` means the C file talks to an operating system or driver, so its job is done by an equivalent rather than a line-by-line port; the equivalent still has to exist and work.

| C source | Owner | State | Missing / notes |
|---|---|---|---|
| q_math, q_shared, huffman, md5 | q | done | ColorBytes3 and va() have no use in Blood |
| cvar, cmd | q | done | owners of map, demo, bind, rcon... must register their completers |
| msg | q | part | MSG_ReadDeltaKeyFloat / WriteDeltaKeyFloat (unused in C); change-vector report not compared with C |
| net_chan, sv_net_chan, cl_net_chan | q | done | |
| net_ip | q + host | done | sockets, DNS, multicast join and local addresses are in the host; SOCKS untested against C |
| json.h | q | done | |
| files, unzip, ioapi, md4 | assets | done | archives also read on demand; FS_FCreateOpenPipeFile is in the host |
| tr_image_tga, _png, _jpg, _bmp, _pcx, puff | assets | done | |
| tr_image_dds, tr_image_pvr | assets | done | |
| r_imageUpsample paths (tr_image) | assets | done | |
| JPEG and PNG writing (screenshots, avi) | assets | done | |
| snd_codec, _wav, _ogg, _opus | assets | done | |
| snd_main, snd_dma, snd_mix, snd_mem, snd_openal | sound | done | 30 seconds of a demo recorded from the base mixer in the browser match stock (levels within 0.3 dB; no further from stock than stock is from itself when it starts recording later); the default OpenAL-style mixer is compared only on scripted scenes; 8-bit, mono and multichannel device formats and s_alDriver dropped (Web Audio decides) |
| snd_adpcm, snd_wavelet (and mu-law) | sound | done | |
| VoIP (client, server, Opus encode, mixing, targeting) | sound + client + server + web | done | voice packets byte-identical with libopus 1.5.2, no error correction; two Chromium pages heard each other through quake-ded with a made-up microphone; no real microphone, no voice in WebKit tried |
| cm_* | cm | done | |
| vm, vm_interpreted | vm | done | |
| vm_x86, vm_armv7l, vm_powerpc, vm_sparc | vm | done | replaced by a WebAssembly translator, used by the page in Chromium and WebKit; native builds interpret |
| be_aas_* including reach and debug | aas | done | not yet run against the real cm and server; per-frame reachability cost unmeasured |
| be_ai_*, be_ea, be_interface, l_* | bot | done | crouch, ladder, BFG-jump and func_bobbing movement compared only on made-up navigation; unused helpers and debug-only messages left out |
| tr_shader, tr_shade, tr_shade_calc, tr_noise, tr_cmds, tr_font | render | done | TrueType fonts are off in stock builds |
| tr_image, tr_backend, tr_glsl, tr_vbo, tr_fbo, tr_dsa, tr_extensions, tr_init, all 30 GLSL files | render | done | 575 programs compile in Chromium and Firefox; pictures of 9 maps and the main settings nearly equal stock (mean mostly under 0.01 of 255) once both round floats alike; r_vertexLight not compared |
| tr_postprocess, tr_flares, tr_shadows, sun shadows, SSAO, HDR tonemap, bokeh, cubemaps, normal/parallax/specular/PBR modes | render + world | part | 47 frames equal C, with stereo, flares, multisampling and portals; flare fades arrive a frame or two late; r_stereoEnabled, and the normal, deluxe, specular, shadow and cube image slots, not compared |
| tr_bsp, tr_world, tr_curve, tr_main, tr_scene, tr_light, tr_marks, tr_sky, tr_surface | world | done | draw lists equal gl2 on 29 frames; stereo and flares not compared with C |
| tr_model, tr_mesh, tr_model_iqm, tr_animation (MDR) | world | done | MDR and IQM compared on synthetic models only |
| common | server | done | journal byte-identical with C; meminfo, zone and hunk logs, CD keys left out; com_speeds accepted but not timed |
| sv_* | server | done | `Server.drop_address` is new, for a host that knows a player's connection is gone; equal to C on 45 scripts; compared with ioq3ded over UDP; heartbeats and authorization never tried against a master server; sv_rankings left out |
| sv_rankings | - | out | needs the closed GRank library, which no longer exists; not compiled by ioquake3 either |
| cl_main, cl_parse, cl_cgame, cl_ui, cl_input, cl_keys, cl_console, cl_scrn | client | done | equal to C on 11 demos and one long key, console and chat session; minimize left out; stock ui.qvm opens its menus over OpenArena's files |
| cl_cin (RoQ video, in-world video shaders) | client | done | |
| cl_avi (video recording) | client | done | files byte for byte equal to C; the page does not offer it yet |
| cl_http_* | web | done | fetch; the download address must allow other origins |
| libmumblelink | - | out | shares memory with a native Mumble app; a browser page cannot |
| sdl_*, qal | web | part | plays in headless Chromium, WebKit and Firefox; pointer lock checked in Chrome, gamepads only simulated, touch tried with system taps in Safari on a simulated iPhone (iOS 27.3), not on a real phone, real microphones not checked; 2 to 4 short sound dropouts while a map loads, none in 60 seconds of play over four maps; dropped files are kept between visits |
| sys_main, sys_unix, con_tty, con_log, null_* | host | part | works on macOS arm64 and compared with ioq3ded; on Linux arm64 and x86-64 (Ubuntu 24.04 containers, x86-64 through Rosetta) it ran all 72 OpenArena maps, bot matches and browser players, and all tests pass on arm64; archives read on demand (25 MB with four bots and a player; ioq3ded 28 MB with four bots); map downloads to the page tested both through the game connection and over HTTP, on one machine; host/socks.blood repeats q.Socks for want of a constructor |
| sys_win32, con_win32, sys_osx, sys_autoupdater, sys_loadlib, asm/* | - | out | platform glue with no counterpart; asm speedups are covered by ordinary code |
| renderergl1 | render | done | its looks are settings: r_classicMipMaps, r_classicLights |

Outside the engine and not planned here: the game rules (they run as compiled QVMs), and the lcc/q3asm compiler that builds them.
