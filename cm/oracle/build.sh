#!/bin/zsh
# Builds the C oracle from copies of the engine sources and (with "fixture") rewrites fixture.txt.
#   cm/oracle/build.sh OUTDIR [fixture]
# -ffp-contract=off and musl's sin/cos make native C give the same bits as a WebAssembly build of the C engine.
set -e
here=${0:A:h}; out=${1:?output directory}; mkdir -p $out/src; out=${out:A}
path_of() { sed -n "s/^pub const $1: str = \"\\(.*\\)\"\$/\\1/p" $here/../../q/paths.blood; }
source $here/../../tools/env.sh
code=$(path_of C_SOURCE); paks=$(path_of OPENARENA)/baseoa
musl=${QB_EMSDK:h}/emscripten/system/lib/libc/musl/src/math
mkdir -p $out/src/qcommon $out/src/musl
cp $code/qcommon/{cm_*.[ch],q_shared.[ch],q_math.c,q_platform.h,qcommon.h,qfiles.h,surfaceflags.h,md4.c} $out/src/qcommon/
cp $musl/{sin,cos,__sin,__cos,__rem_pio2,__rem_pio2_large}.c $here/libm.h $out/src/musl/
cp $here/{harness,made}.c $out/src/qcommon/
# The engine refuses its own capsule handle (CM_ClipHandleToModel); let it through so capsules can be compared.
sed -i '' 's/if ( handle == BOX_MODEL_HANDLE ) {/if ( handle == BOX_MODEL_HANDLE || handle == CAPSULE_MODEL_HANDLE ) {/' $out/src/qcommon/cm_load.c
# Let the harness reset the debug block between maps, and stop where the engine would write past its grid.
sed -i '' -e 's/^static qboolean		debugBlock;/qboolean debugBlock;/' -e 's/^static vec3_t		debugBlockPoints/vec3_t debugBlockPoints/' \
  -e 's/^		grid->width += 2;/&/' -e 's/^		\/\/ make room for two additional columns/&/' $out/src/qcommon/cm_patch.c
perl -0pi -e 's/(static void CM_SubdivideGridColumns.*?)(\n\s*for \( j = 0 ; j < grid->height ; j\+\+ \) \{\n\s*vec3_t\s+prev)/$1\n\t\tif ( grid->width + 2 > MAX_GRID_SIZE ) Com_Error( ERR_DROP, "patch curves too much to subdivide" );$2/s or die "grid check"' $out/src/qcommon/cm_patch.c
srcs=($out/src/qcommon/{cm_load,cm_trace,cm_patch,cm_polylib,cm_test,md4,q_math,q_shared,harness}.c $out/src/musl/{sin,cos,__sin,__cos,__rem_pio2,__rem_pio2_large}.c)
flags=(${=ORACLE_FLAGS:--O3} -DNDEBUG -std=gnu99 -fno-strict-aliasing -ffp-contract=off -w -Dsin=musl_sin -Dcos=musl_cos -I$out/src/musl)
clang $flags $srcs -o $out/oracle -lm
for pak in $paks/*.pk3; do
  [[ -d $out/maps/${pak:t:r} ]] || { mkdir -p $out/maps/${pak:t:r}; unzip -qjo $pak 'maps/*.bsp' -d $out/maps/${pak:t:r} 2>/dev/null || true; }
done
if [[ $2 == fixture ]]; then
  { $out/oracle angles 200000; $out/oracle windings 20000; for s in 1 2 3 4 5 6; do $out/oracle patches $s 80; done; $out/oracle faults; $out/oracle made 200
    for m in $out/maps/*/*.bsp; do $out/oracle hash $m 30 2 ${m:h:t}/${m:t:r}; done } > $here/fixture.txt
fi
