#!/bin/zsh
# Rebuilds the expected results from the engine's C source.
#   render/oracle/build.sh ENGINE_CODE GAME_PAKS
# ENGINE_CODE is ioquake3's "code" folder (it is copied first; nothing is written there) and GAME_PAKS a
# folder of pk3 files. Needs Apple clang. Add "full" to print the shaders in full instead of hashes.
set -e
here=${0:A:h}
tmp=$(mktemp -d)
trap 'rm -rf $tmp' EXIT
mkdir $tmp/game
for pak in $2/*.pk3; do unzip -qo $pak -d $tmp/game; done
cp -R $1/renderergl1 $1/renderergl2 $1/renderercommon $1/qcommon $1/asm $1/sys $tmp/ 2>/dev/null || true
flags=(-w -O1 -DNDEBUG -ffp-contract=off -I$tmp/renderergl2 -I$1/thirdparty/SDL2-2.32.8/include)
link() { # NAME OBJECT...
  local name=$1; shift
  $here/stubs.sh $@ > $tmp/$name.stubs.c
  clang -w $tmp/$name.stubs.c $@ -o $tmp/$name
}
for f in q_shared q_math; do clang $flags -c $tmp/qcommon/$f.c -o $tmp/$f.o; done
for fat in 0 5; do
  clang $flags -DFAT_PIECE=$fat -c $here/shader_dump.c -o $tmp/shader_dump$fat.o
  link shader_dump$fat $tmp/shader_dump$fat.o $tmp/q_shared.o $tmp/q_math.o
done
$tmp/shader_dump0 $tmp/game $here $3 > $here/shaders.txt
VARIANT=1 $tmp/shader_dump5 $tmp/game $here $3 > $here/shaders_fat.txt
VARIANT=2 $tmp/shader_dump0 $tmp/game $here $3 > $here/shaders_rich.txt
VARIANT=3 $tmp/shader_dump0 $tmp/game $here $3 > $here/shaders_plain.txt

# the arithmetic
sed -n '/^	for ( i = 0; i < FUNCTABLE_SIZE; i++ )/,/^	}/p' $tmp/renderergl2/tr_init.c > $tmp/renderergl2/tables.inc
clang $flags -c $here/math_dump.c -o $tmp/math_dump.o
clang $flags -c $here/image_part.c -o $tmp/image_part.o
for f in renderergl2/tr_shade_calc renderergl2/tr_main renderergl2/tr_surface renderergl2/tr_vbo renderergl2/tr_shadows renderergl2/tr_extramath; do
  clang $flags -c $tmp/$f.c -o $tmp/$(basename $f).o
done
clang $flags -Drand=oracle_rand -c $tmp/renderercommon/tr_noise.c -o $tmp/tr_noise.o
link math_dump $tmp/{math_dump,image_part,tr_shade_calc,tr_main,tr_surface,tr_vbo,tr_shadows,tr_extramath,tr_noise,q_shared,q_math}.o
$tmp/math_dump > $here/math.bin

# the older renderer's mipmaps, and imagelist
clang -w -O1 -DNDEBUG -I$tmp/renderergl1 -I$1/thirdparty/SDL2-2.32.8/include -c $here/mips_gl1.c -o $tmp/mips_gl1.o
link mips_gl1 $tmp/{mips_gl1,q_shared,q_math}.o
$tmp/mips_gl1 > $here/mips_gl1.bin
clang $flags -c $here/image_list.c -o $tmp/image_list.o
link image_list $tmp/{image_list,q_shared,q_math}.o
$tmp/image_list > $here/image_list.txt
