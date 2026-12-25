#!/bin/zsh
# Builds the C oracle from copies of the engine sources and (with "fixture") rewrites fixture.txt.
#   cm/oracle/build.sh OUTDIR [fixture]
# -ffp-contract=off and musl's sin/cos make native C give the same bits as the shipped WebAssembly build.
set -e
here=${0:A:h}; out=${1:?output directory}; mkdir -p $out/src; out=${out:A}
pro=../eliminate-pro
code=$pro/engine/code
musl=$pro/.tools/emsdk/upstream/emscripten/system/lib/libc/musl/src/math
mkdir -p $out/src/qcommon $out/src/musl
cp $code/qcommon/{cm_*.[ch],q_shared.[ch],q_math.c,q_platform.h,qcommon.h,qfiles.h,surfaceflags.h,md4.c} $out/src/qcommon/
cp $musl/{sin,cos,__sin,__cos,__rem_pio2,__rem_pio2_large}.c $here/libm.h $out/src/musl/
cp $here/harness.c $out/src/qcommon/
# The engine refuses its own capsule handle (CM_ClipHandleToModel); let it through so capsules can be compared.
sed -i '' 's/if ( handle == BOX_MODEL_HANDLE ) {/if ( handle == BOX_MODEL_HANDLE || handle == CAPSULE_MODEL_HANDLE ) {/' $out/src/qcommon/cm_load.c
srcs=($out/src/qcommon/{cm_load,cm_trace,cm_patch,cm_polylib,cm_test,md4,q_math,q_shared,harness}.c $out/src/musl/{sin,cos,__sin,__cos,__rem_pio2,__rem_pio2_large}.c)
flags=(-O3 -DNDEBUG -std=gnu99 -fno-strict-aliasing -ffp-contract=off -w -Dsin=musl_sin -Dcos=musl_cos -I$out/src/musl)
clang $flags $srcs -o $out/oracle -lm
if [[ $2 == fixture ]]; then
  { $out/oracle angles 200000; $out/oracle windings 20000; $out/oracle synth $pro/gamedata/baseq3/maps/courtyard.bsp 30; for m in $pro/gamedata/baseq3/maps/*.bsp; do $out/oracle hash $m 30 16; done } > $here/fixture.txt
fi
