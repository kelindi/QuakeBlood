#!/bin/sh
# Plays a demo in the stock engine without showing a window, for pictures to compare with the page's (macOS).
#   web/oracle/stock.sh WORK_DIR STOCK_APP REFERENCE_CODE BASE_PATH BASE_GAME SCRIPT [RENDERER]
# STOCK_APP is ioquake3.app, BASE_PATH the folder that holds BASE_GAME, SCRIPT a file of console commands such as
#   timedemo 1 / demo NAME / wait 200 / screenshot a / quit
# RENDERER is opengl2, or proxy to write every entity, light and scene into WORK_DIR/drawn.txt as well.
# Pictures land in WORK_DIR/home/BASE_GAME/screenshots; then:
#   node web/oracle/compare.mjs OURS.tga PICTURES PREFIX OUT.png [left,top,right,bottom]
# Two things make a fair comparison. The stock interpreter on ARM rounds floats to integers where x86 and this port
# truncate: set vm.Options.round_floats in a scratch copy. And with s_initsound 0, as here, cgame gets no sound
# handles and so draws fewer random numbers: let CG_S_REGISTERSOUND give 0 there too.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$1; app=$2; code=$3; base=$4; game=$5; script=$6; renderer=${7:-opengl2}
mkdir -p "$work/home/$game"
cp "$app"/Contents/MacOS/* "$work/"
cp "$script" "$work/home/$game/side.cfg"
cd "$work"
clang -dynamiclib -framework Cocoa "$here/quiet.m" libSDL2-2.0.0.dylib -o quiet.dylib
clang -O1 -dynamiclib -I"$code" "$here/proxy.c" -o renderer_proxy.dylib
run() { perl -e '$ENV{DYLD_INSERT_LIBRARIES}=shift; $ENV{SDL_MAC_BACKGROUND_APP}=1; alarm 90; exec @ARGV' "$work/quiet.dylib" ./ioquake3 "$@" < /dev/null 2>&1; }
# without the library a window would open
run --version | grep -q "quiet: loaded" || { echo "the quiet library does not load"; exit 1; }
run +set fs_basepath "$base" +set fs_homepath "$work/home" +set com_basegame "$game" +set com_hunkMegs 512 +set net_enabled 0 \
  +set cl_renderer "$renderer" +set r_fullscreen 0 +set r_mode -1 +set r_customwidth 1280 +set r_customheight 720 \
  +set s_initsound 0 +set in_mouse 0 +set sv_pure 0 +set r_picmip 0 +set r_ext_compressed_textures 0 \
  +set r_ext_multisample 0 +set r_ext_framebuffer_multisample 0 +set r_ext_texture_filter_anisotropic 0 \
  +set com_maxfps 0 +set con_notifytime -1 +exec side.cfg
