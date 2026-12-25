#!/bin/sh
# Builds the C reference programs for the sound tests and regenerates the fixtures.
#   sound/oracle/build.sh ENGINE_DIR GAME_DIR
# ENGINE_DIR is the ioquake3 checkout (…/eliminate-pro/engine), GAME_DIR the folder that holds
# sound/ (…/gamedata/baseq3). Nothing is written to either: the C files are copied to a
# temporary directory first.
set -eu
engine=$1
game=$2
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/code"
for d in client qcommon renderercommon ui cgame game botlib server sys; do
    mkdir -p "$tmp/code/$d"
    cp "$engine/code/$d"/*.h "$tmp/code/$d/" 2>/dev/null || true
done
cp "$engine"/code/client/snd_*.c "$tmp/code/client/"
cp "$engine"/code/qcommon/q_shared.c "$engine"/code/qcommon/q_math.c "$tmp/code/qcommon/"
cp "$here"/*.c "$here"/*.h "$tmp/code/client/"
al=$(echo "$engine"/code/thirdparty/openal-soft-*/include)
# al_oracle.c includes snd_openal.c, so headers are seen twice.
for h in "$tmp"/code/*/*.h; do sed -i '' '1s/^/#pragma once\
/' "$h"; done
# The browser build is not __APPLE__, so it gets the 128-source limit.
sed -i '' 's/#define MAX_SRC 64/#define MAX_SRC 128/' "$tmp/code/client/snd_openal.c"
# Zeroed sound memory, so that reads past the end of a sound repeat.
sed -i '' 's/malloc(scs\*sizeof(sndBuffer) )/calloc(scs, sizeof(sndBuffer))/' "$tmp/code/client/snd_mem.c"
# No fused multiply-add: WebAssembly has none.
flags="-O1 -w -ffp-contract=off -fwrapv -DSTANDALONE -DBOTLIB_NO"
cd "$tmp/code/client"
clang $flags -o "$tmp/base" base_oracle.c snd_dma.c snd_mix.c snd_mem.c snd_adpcm.c snd_wavelet.c \
    ../qcommon/q_shared.c ../qcommon/q_math.c -lm
clang $flags -DUSE_OPENAL -DUSE_INTERNAL_OPENAL_HEADERS -I"$al" -I"$al/AL" -o "$tmp/al" al_oracle.c \
    ../qcommon/q_shared.c ../qcommon/q_math.c -lm
[ -n "${KEEP:-}" ] && cp "$tmp/base" "$tmp/al" "$KEEP/"
for s in "$here"/base_*.txt; do "$tmp/base" "$game" < "$s" > "${s%.txt}.out"; done
for s in "$here"/al_*.txt; do "$tmp/al" "$game" < "$s" > "${s%.txt}.out"; done
