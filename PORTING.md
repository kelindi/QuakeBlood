# Porting ledger

**Scope: the whole engine.** This is a general Quake 3 engine, not one for a particular game, so every feature is ported whether or not the sample content uses it. "The game has no files like that" is not a reason to skip; it only means the test needs synthetic input or a C oracle.

A row is `done` only when it is on `main`, tested, and has no known gaps. `part` lists what is missing. `wip` is being written. `todo` has not started. `browser` means the C file talks to an operating system or driver, so its job is done by an equivalent rather than a line-by-line port; the equivalent still has to exist and work.

| C source | Owner | State | Missing / notes |
|---|---|---|---|
| q_math, q_shared, huffman, md5 | q | part | md5 (sv/cl guid, pure checks); COM_Parse token limit and bytes >= 128 in tokens.blood |
| cvar, cmd | q | part | tab completion (Field_AutoComplete, per-command completion) |
| msg | q | part | cl_shownet printing, MSG_ReportChangeVectors |
| net_chan, sv_net_chan, cl_net_chan | q | part | cl/sv_packetdelay queues, legacy protocol mode, client/server scrambling layers |
| net_ip | q | todo | address parsing, comparison, LAN classing, IPv4 and IPv6, bans support; packets go through a host transport interface |
| json.h | q | todo | used by server browser and stats |
| files, unzip, ioapi, md4 | assets | part | deferred pure-server reordering; listing root with "" and "/" |
| tr_image_tga, _png, _jpg, _bmp, _pcx, puff | assets | part | JPEG chroma upsampling must match jpeg-9f; 16-bit BMP fails safely |
| tr_image_dds, tr_image_pvr | assets | todo | all formats the C loaders accept, plus decode to RGBA where the GPU lacks them |
| r_imageUpsample paths (tr_image) | assets | todo | |
| JPEG and PNG writing (screenshots, avi) | assets | todo | |
| snd_codec, _wav, _ogg, _opus | assets | part | Vorbis and Opus decoding, streaming reads |
| snd_main, snd_dma, snd_mix, snd_mem, snd_openal | sound | part | s_info, s_list, com_soundMegs paging, capture |
| snd_adpcm, snd_wavelet (and mu-law) | sound | todo | |
| VoIP (client, server, Opus encode, mixing, targeting) | sound | todo | codec in assets, transport in server/client |
| cm_* | cm | wip | |
| vm, vm_interpreted | vm | wip | includes vmprofile, vminfo, symbol loading |
| vm_x86, vm_armv7l, vm_powerpc, vm_sparc | vm | todo | browser: their job (native-speed game code) is done by translating QVM to WebAssembly |
| be_aas_* including reach and debug | aas | wip | |
| be_ai_*, be_ea, be_interface, l_* | bot | wip | |
| tr_shader, tr_shade, tr_shade_calc, tr_noise, tr_cmds, tr_font | render | wip | |
| tr_image, tr_backend, tr_glsl, tr_vbo, tr_fbo, tr_dsa, tr_extensions, tr_init, all 30 GLSL files | render | wip | WebGL2 back end |
| tr_postprocess, tr_flares, tr_shadows, sun shadows, SSAO, HDR tonemap, bokeh, cubemaps, normal/parallax/specular/PBR modes | render + world | wip | |
| tr_bsp, tr_world, tr_curve, tr_main, tr_scene, tr_light, tr_marks, tr_sky, tr_surface | world | wip | |
| tr_model, tr_mesh, tr_model_iqm, tr_animation (MDR) | world | wip | |
| common | server | todo | Com_Frame, journal, error recovery, com_ cvars |
| sv_* | server | todo | |
| sv_rankings | - | out | needs the closed GRank library, which no longer exists; not compiled by ioquake3 either |
| cl_main, cl_parse, cl_cgame, cl_ui, cl_input, cl_keys, cl_console, cl_scrn | client | todo | demos (record, play, timedemo), server browser, downloads |
| cl_cin (RoQ video, in-world video shaders) | client | todo | |
| cl_avi (video recording) | client | todo | |
| cl_http_* | web | todo | browser: fetch |
| libmumblelink | - | out | shares memory with a native Mumble app; a browser page cannot |
| sdl_*, qal | web | todo | browser: canvas, keyboard, mouse, pointer lock, gamepad, touch, fullscreen, Web Audio |
| sys_main, sys_unix, con_tty, con_log, null_* | host | todo | native dedicated server in Blood, needed for online play |
| sys_win32, con_win32, sys_osx, sys_autoupdater, sys_loadlib, asm/* | - | out | platform glue with no counterpart; asm speedups are covered by ordinary code |
| renderergl1 | render | todo | not a second renderer: any look or option only it offers becomes a setting |

Outside the engine and not planned here: the game rules (they run as compiled QVMs), and the lcc/q3asm compiler that builds them.
