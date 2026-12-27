#!/bin/sh
# Builds the C side of the comparison tests and rewrites assets/fixtures/*.txt.
# The engine's own files.c, unzip.c, image loaders, mipmap code and WAV codec are copied to a
# temporary folder and compiled with Apple clang; nothing is written beside the originals.
# usage: assets/oracle/build.sh   (from the workspace root)
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
path() { sed -n "s/^pub const $1: str = \"\(.*\)\"/\1/p" "$HERE/../../q/paths.blood"; }
SRC=$PWD/$(path C_SOURCE)
OA=$PWD/$(path OPENARENA)
OUT=$(cd "$HERE/../fixtures" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/code/thirdparty" "$T/home"
cp -R "$SRC/qcommon" "$SRC/renderercommon" "$SRC/client" "$SRC/sys" "$SRC/botlib" "$SRC/game" "$SRC/cgame" "$SRC/ui" "$SRC/renderergl2" "$T/code/"
cp -R "$SRC/thirdparty/jpeg-9f" "$SRC/thirdparty/zlib-1.3.1" "$SRC/thirdparty/SDL2-2.32.8" "$SRC/thirdparty/libogg-1.3.6" "$SRC/thirdparty/libvorbis-1.3.7" "$SRC/thirdparty/opus-1.5.2" "$SRC/thirdparty/opusfile-0.12" "$T/code/thirdparty/"
cp "$HERE/oracle.c" "$HERE/craft.c" "$HERE/sounds.c" "$T/code/"
cd "$T/code"
{
  sed -n '/^qboolean Com_CharIsOneOfCharset/,/^}/p;/^char \*Com_StringContains/,/^}/p;/^int Com_Filter(/,/^}/p;/^int Com_FilterPath(/,/^}/p' qcommon/common.c
  sed -n '/^static void Sys_ListFilteredFiles/,/^}/p;/^void Sys_ListFilteredFiles/,/^}/p;/^char \*\*Sys_ListFiles/,/^}/p' sys/sys_unix.c
} > listing.inc
# The mipmap functions are static in a file that needs OpenGL, so lift them out.
{
  sed -n '/^static void ResampleTexture/,/^}/p' renderergl2/tr_image.c
  sed -n '/^static void R_MipMapsRGB/,/^}/p' renderergl2/tr_image.c
  sed -n '/^static void R_MipMapNormalHeight/,/^}/p' renderergl2/tr_image.c
} > mips.inc
{
  sed -n '/^static void ResampleTexture/,/^}/p;/^static void R_MipMapsRGB/,/^}/p;/^static void R_MipMapNormalHeight/,/^}/p' renderergl2/tr_image.c
  sed -n '/^static void RGBAtoYCoCgA/,/^#undef COPYSAMPLE/p' renderergl2/tr_image.c
  sed -n '/^static qboolean RawImage_ScaleToPower2/,/^}/p' renderergl2/tr_image.c
} > upsample.inc
JPEG=$(cd thirdparty/jpeg-9f && ls j*.c)
CF="-O2 -w -ffp-contract=off -DUSE_CODEC_VORBIS -DUSE_CODEC_OPUS -DUSE_INTERNAL_JPEG -DNDEBUG -DPRODUCT_VERSION=\"oracle\" -Ithirdparty/jpeg-9f -Ithirdparty/zlib-1.3.1 -Ithirdparty/SDL2-2.32.8/include -Iqcommon -Irenderercommon"
# INT32 is a long in jpeglib, which is 32 bits in a browser build; only broken files can tell.
CF="$CF -DXMD_H -DINT16=short -DINT32=int -fwrapv"
# The sound libraries, with the settings of the engine's own build.
OGG="-Ithirdparty/libogg-1.3.6/include -Ithirdparty/libvorbis-1.3.7/include"
OPUS="-DOPUS_BUILD -DHAVE_LRINTF -DFLOATING_POINT -DFLOAT_APPROX -DUSE_ALLOCA -Ithirdparty/opus-1.5.2/include -Ithirdparty/opus-1.5.2/celt -Ithirdparty/opus-1.5.2/silk -Ithirdparty/opus-1.5.2/silk/float -Ithirdparty/opus-1.5.2/src -Ithirdparty/opusfile-0.12/include"
mkdir lib
library() { # flags, then files
  flags=$1; shift
  for f in "$@"; do echo "$f"; done | xargs -P 4 -I{} sh -c 'cc -O2 -w -ffp-contract=off -DNDEBUG -DUSE_CODEC_VORBIS -DUSE_CODEC_OPUS -Iqcommon -Iclient -Ithirdparty/SDL2-2.32.8/include $1 -c "$2" -o "lib/$(echo "$2" | tr / _).o"' - "$flags" {}
}
library "$OGG" thirdparty/libogg-1.3.6/src/*.c client/snd_codec.c client/snd_codec_ogg.c
library "$OGG -Ithirdparty/libvorbis-1.3.7/lib" thirdparty/libvorbis-1.3.7/lib/*.c
library "$OGG $OPUS" thirdparty/opus-1.5.2/*/*.c thirdparty/opus-1.5.2/silk/float/*.c thirdparty/opusfile-0.12/src/*.c client/snd_codec_opus.c
library "$OGG $OPUS" sounds.c thirdparty/zlib-1.3.1/crc32.c qcommon/q_shared.c
cc lib/*.o -lm -o sounds
./sounds "$OUT"
[ "${1:-}" = sounds ] && exit 0
rm lib/sounds.c.o lib/thirdparty_zlib* lib/qcommon*
OBJ=""
for f in thirdparty/zlib-1.3.1/inflate.c thirdparty/zlib-1.3.1/inffast.c thirdparty/zlib-1.3.1/inftrees.c thirdparty/zlib-1.3.1/adler32.c thirdparty/zlib-1.3.1/crc32.c thirdparty/zlib-1.3.1/zutil.c \
  qcommon/files.c qcommon/unzip.c qcommon/ioapi.c qcommon/md4.c renderercommon/puff.c qcommon/q_shared.c qcommon/q_math.c \
  renderercommon/tr_image_tga.c renderercommon/tr_image_png.c renderercommon/tr_image_jpg.c renderercommon/tr_image_bmp.c renderercommon/tr_image_pcx.c \
  client/snd_codec_wav.c oracle.c $(for j in $JPEG; do echo thirdparty/jpeg-9f/$j; done); do
  o=$(echo "$f" | tr / _).o
  cc $CF -c "$f" -o "$o"
  OBJ="$OBJ $o"
done
cc $OBJ lib/*.o -lm -o oracle
for f in renderercommon/tr_image_pvr.c renderergl2/tr_image_dds.c craft.c; do cc $CF -Irenderergl2 -c "$f" -o "craft_$(basename "$f").o"; done
cc craft_*.o renderercommon_tr_image_jpg.c.o thirdparty_jpeg-9f_*.o qcommon_q_math.c.o qcommon_q_shared.c.o thirdparty_zlib-1.3.1_crc32.c.o -lm -o craft
./craft "$OUT"
./oracle files "$OA" "$T/home" "$OUT" baseoa
./oracle openarena "$OA" "$T/home" "$OUT" baseoa "for p in '$OA'/baseoa/*.pk3; do unzip -Z1 \"\$p\"; done" mips
# made-up PNG files, as OpenArena has only a few
rm -rf "$OUT/png"
python3 -I "$HERE/make_png.py" "$OUT/png"
mkdir -p "$T/loose/loose"
cp "$OUT"/png/*.png "$T/loose/loose/"
echo > "$T/loose/loose/default.cfg" # the file system wants one
./oracle png "$T/loose" "$T/home" "$OUT" loose "cd '$OUT/png' && find . -type f | sed 's/^\.\///'"
rm "$OUT/sounds_png.txt" # there are none
