#!/bin/sh
# Builds the C side of the comparison tests and rewrites assets/fixtures/*.txt.
# The engine's own files.c, unzip.c, image loaders, mipmap code and WAV codec are copied to a
# temporary folder and compiled with Apple clang; nothing is written beside the originals.
# usage: assets/oracle/build.sh   (from the workspace root)
set -eu
SRC=${QB_C_SOURCE:-../eliminate-pro/engine/code}
DATA=${QB_PAKS:-../eliminate-pro/build/data}
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$(cd "$HERE/../fixtures" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/code/thirdparty" "$T/base/eliminate" "$T/home"
cp -R "$SRC/qcommon" "$SRC/renderercommon" "$SRC/client" "$SRC/sys" "$SRC/botlib" "$SRC/game" "$SRC/cgame" "$SRC/ui" "$SRC/renderergl2" "$T/code/"
cp -R "$SRC/thirdparty/jpeg-9f" "$SRC/thirdparty/zlib-1.3.1" "$SRC/thirdparty/SDL2-2.32.8" "$T/code/thirdparty/"
cp "$HERE/oracle.c" "$T/code/oracle.c"
ln -s "$DATA/data.pk3" "$T/base/eliminate/data.pk3"
ln -s "$DATA/code.pk3" "$T/base/eliminate/code.pk3"
cd "$T/code"
# The mipmap functions are static in a file that needs OpenGL, so lift them out.
{
  sed -n '/^static void ResampleTexture/,/^}/p' renderergl2/tr_image.c
  sed -n '/^static void R_MipMapsRGB/,/^}/p' renderergl2/tr_image.c
  sed -n '/^static void R_MipMapNormalHeight/,/^}/p' renderergl2/tr_image.c
} > mips.inc
JPEG=$(cd thirdparty/jpeg-9f && ls j*.c)
CF="-O2 -w -ffp-contract=off -DUSE_INTERNAL_JPEG -DNDEBUG -DPRODUCT_VERSION=\"oracle\" -Ithirdparty/jpeg-9f -Ithirdparty/zlib-1.3.1 -Ithirdparty/SDL2-2.32.8/include -Iqcommon -Irenderercommon"
OBJ=""
for f in thirdparty/zlib-1.3.1/inflate.c thirdparty/zlib-1.3.1/inffast.c thirdparty/zlib-1.3.1/inftrees.c thirdparty/zlib-1.3.1/adler32.c thirdparty/zlib-1.3.1/crc32.c thirdparty/zlib-1.3.1/zutil.c \
  qcommon/files.c qcommon/unzip.c qcommon/ioapi.c qcommon/md4.c renderercommon/puff.c qcommon/q_shared.c qcommon/q_math.c \
  renderercommon/tr_image_tga.c renderercommon/tr_image_png.c renderercommon/tr_image_jpg.c renderercommon/tr_image_bmp.c renderercommon/tr_image_pcx.c \
  client/snd_codec_wav.c oracle.c $(for j in $JPEG; do echo thirdparty/jpeg-9f/$j; done); do
  o=$(echo "$f" | tr / _).o
  cc $CF -c "$f" -o "$o"
  OBJ="$OBJ $o"
done
cc $OBJ -lm -o oracle
./oracle "$T/base" "$T/home" "$OUT" real
# names/ is frozen: delete it to take the game's current file names
if [ ! -f "$OUT/names/data.pk3" ]; then
  mkdir -p "$OUT/names"
  python3 -I "$HERE/names.py" "$DATA" "$OUT/names"
fi
mkdir -p "$T/frozen"
ln -s "$OUT/names" "$T/frozen/eliminate"
./oracle "$T/frozen" "$T/home" "$OUT" names
