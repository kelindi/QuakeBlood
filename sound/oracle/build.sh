#!/bin/sh
# Builds the C reference programs for the sound tests and regenerates the fixtures.
#   sound/oracle/build.sh ENGINE_DIR GAME_DIR
# ENGINE_DIR is an ioquake3 checkout, GAME_DIR a folder with the sound/ of OpenArena's pak0.pk3 (see
# README.md). Nothing is written to either: the C files are copied to a temporary directory first.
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
# Sound memory is cleared when it is handed out, so that reads past the end of a sound repeat; mu-law
# gets its own zero.
sed -i '' 's/v->next = NULL;/memset(v, 0, sizeof *v);/' "$tmp/code/client/snd_mem.c"
awk '/^void encodeMuLaw/ { mu = 1 } { print } mu && /SND_malloc/ { print "memset(newchunk->sndChunk, 0xff, sizeof newchunk->sndChunk);"; mu = 0 }' \
    "$tmp/code/client/snd_wavelet.c" > "$tmp/w.c" && mv "$tmp/w.c" "$tmp/code/client/snd_wavelet.c"
# The compression methods S_LoadSound has but never uses, chosen by the scenario; wavelets for sounds
# of 16 blocks up instead of 6400.
sed -i '' 's/compressed = qfalse;/extern int snd_mode; compressed = compressed \&\& snd_mode == 1;/' "$tmp/code/client/snd_dma.c"
sed -i '' -e 's/^#if 0/#if 1/' -e 's/^qboolean S_LoadSound/extern int snd_mode; &/' \
    -e 's/if (info.channels == 1 \(.*\)SND_CHUNK_SIZE\*16)/if (snd_mode == 3 \&\& info.channels == 1 \1SND_CHUNK_SIZE*16)/' \
    -e 's/if (info.channels == 1 \(.*\)SND_CHUNK_SIZE\*6400)/if (snd_mode == 2 \&\& info.channels == 1 \1SND_CHUNK_SIZE*16)/' "$tmp/code/client/snd_mem.c"
[ "$(grep -c 'snd_mode ==' "$tmp/code/client/snd_mem.c")" = 2 ]
# No fused multiply-add: WebAssembly has none.
flags="-O1 -w -ffp-contract=off -fwrapv -DSTANDALONE -DBOTLIB_NO"
cd "$tmp/code/client"
clang $flags -o "$tmp/base" base_oracle.c snd_dma.c snd_mix.c snd_mem.c snd_adpcm.c snd_wavelet.c \
    ../qcommon/q_shared.c ../qcommon/q_math.c -lm
clang $flags -DUSE_OPENAL -DUSE_INTERNAL_OPENAL_HEADERS -I"$al" -I"$al/AL" -o "$tmp/al" al_oracle.c \
    ../qcommon/q_shared.c ../qcommon/q_math.c -lm
# The voice chat code: whole functions, and three blocks out of larger ones.
fn() { awk -v f="$2" '$0 ~ "^[a-z].*[ *]" f " ?\\(" && !/;/ { p = 1 } p { print } /^}/ { p = 0 }' "$engine/code/$1"; }
block() { awk -v s="$2" '/#ifdef USE_VOIP/ { b = ""; p = 1; next } /^#endif/ { if (p && index(b, s)) { printf "%s", b; exit } p = 0 } p { b = b $0 "\n" }' "$engine/code/$1"; }
{
    fn qcommon/common.c Com_IsVoipTarget
    for f in CL_UpdateVoipIgnore CL_UpdateVoipGain CL_Voip_f CL_VoipNewGeneration CL_VoipParseTargets CL_CaptureVoip; do fn client/cl_main.c $f; done
    for f in CL_ShouldIgnoreVoipSender CL_PlayVoip CL_ParseVoip; do fn client/cl_parse.c $f; done
    fn client/cl_scrn.c SCR_DrawVoipMeter
    for f in SV_UpdateVoipIgnore SV_Voip_f SV_ShouldIgnoreVoipSender SV_UserVoip; do fn server/sv_client.c $f; done
    fn server/sv_snapshot.c SV_WriteVoipToClient
    echo 'static void start_voip(void) {'; block client/cl_cgame.c opus_encoder_create; echo '}'
    echo 'static void stop_voip(void) {'; block client/cl_main.c opus_encoder_destroy; echo '}'
    echo 'static void write_voip(msg_t *to) {'; echo '#define buf (*to)'; block client/cl_input.c clc_voipOpus | sed 's/MSG_Init (&fakemsg/memset(fakedata, 0, sizeof fakedata); &/'; echo '#undef buf'; echo '}'
} > voip_parts.h
cp "$engine"/code/qcommon/msg.c "$engine"/code/qcommon/huffman.c ../qcommon/
opus=$(echo "$engine"/code/thirdparty/opus-1*/include)
clang $flags -DUSE_VOIP -I"$opus" -o "$tmp/voip" voip_oracle.c ../qcommon/msg.c ../qcommon/huffman.c ../qcommon/q_shared.c ../qcommon/q_math.c -lm
[ -n "${KEEP:-}" ] && cp "$tmp/base" "$tmp/al" "$tmp/voip" "$KEEP/"
for s in "$here"/base_*.txt; do "$tmp/base" "$game" < "$s" > "${s%.txt}.out"; done
for s in "$here"/al_*.txt; do "$tmp/al" "$game" < "$s" > "${s%.txt}.out"; done
"$tmp/voip" < "$here/voip.txt" > "$here/voip.out"
