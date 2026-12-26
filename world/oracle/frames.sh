#!/bin/sh
# Rebuilds frames.txt, the draw calls of whole C frames that frame_list_tests.blood compares with.
# usage: world/oracle/frames.sh WORK_DIR REFERENCE_CODE_DIR DATA_DIR
# DATA_DIR holds everything but the sounds from every pk3 in the sample game's base folder, later packs over
# earlier ones; pak2-players-mature comes before pak2-players, as the engine sorts them. scripts.lst is the order in which the engine's file system lists the shader scripts.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$1; ref=$2; data=$3
rm -rf "$work"; mkdir -p "$work"
for d in renderergl2 renderercommon qcommon; do cp -R "$ref/$d" "$work/$d"; done
sdl=$(ls -d "$ref"/thirdparty/SDL2-*/include | head -1)
cp "$here/frames_oracle.c" "$work/renderergl2/"
cd "$work/renderergl2"
flags="-O1 -g -DNDEBUG -ffp-contract=off -w -Drand=oracle_rand -Dsrand=oracle_srand -DUSE_INTERNAL_SDL_HEADERS -I$sdl"
for f in tr_*.c frames_oracle.c ../renderercommon/tr_font.c ../renderercommon/tr_noise.c ../renderercommon/puff.c ../qcommon/q_math.c ../qcommon/q_shared.c; do
    clang $flags -c $f -o "$work/$(basename $f .c).o"
done
cd "$work"
clang *.o -o frames_oracle
while read -r line; do echo "$line" | ./frames_oracle "$data" "$here/scripts.lst"; done < "$here/frames.lst" > "$here/frames.txt"
wc "$here/frames.txt"
