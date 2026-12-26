#!/bin/zsh
# Builds the C server oracle from copies of the engine's sources and (with "fixtures") rewrites fixtures/.
#   server/oracle/build.sh OUTDIR [fixtures]
# No fused multiply-add and musl's sin, cos and atan2: what a WebAssembly build of the C engine computes.
set -e
here=${0:A:h}; out=${1:?output directory}; mkdir -p $out/src; out=${out:A}
path_of() { sed -n "s/^pub const $1: str = \"\\(.*\\)\"\$/\\1/p" $here/../../q/paths.blood; }
source $here/../../tools/env.sh
code=$(path_of C_SOURCE); arena=$(path_of OPENARENA)
musl=${QB_EMSDK:h}/emscripten/system/lib/libc/musl/src/math
rm -rf $out/src; mkdir -p $out/src/{musl,oracle,home} $out/base/baseoa
for d in qcommon server botlib game sys null client cgame ui asm renderercommon thirdparty; do [[ -d $code/$d ]] && cp -R $code/$d $out/src/$d; done
cp $musl/{sin,cos,atan2,atan,__sin,__cos,__rem_pio2,__rem_pio2_large}.c $here/libm.h $out/src/musl/
cp $here/oracle.c $out/src/oracle/
grep -v '#include "client.h"' $code/client/cl_net_chan.c > $out/src/oracle/cl_net_chan.inc
for p in pak0 pak1-maps pak6-misc pak6-patch085 pak6-patch088; do ln -sf $arena/baseoa/$p.pk3 $out/base/baseoa/$p.pk3; done
cd $out/src
# botlib as wasm32 sees it, where long is 32 bits wide
for f in botlib/l_*.[ch] botlib/be_*.[ch] botlib/botlib.h; do
  sed -i '' -e 's/unsigned long int/unsigned int/g' -e 's/signed long int/signed int/g' \
    -e 's/long int/int/g' -e 's/(unsigned long) *\([*t]\)/(unsigned int)\1/g' -e 's/labs(/abs(/g' -e 's/%ld/%d/g' $f
done
# time stands still except where Com_Frame sleeps
perl -0pi -e 's/if\(com_busyWait->integer \|\| timeVal < 1\)\s*NET_Sleep\(0\);\s*else\s*NET_Sleep\(timeVal - 1\);/oracle_sleep(timeVal, Com_TimeVal(minMsec));/ or die; s/^void Com_Frame/void oracle_sleep(int, int);\nvoid Com_Frame/m' qcommon/common.c
sed -i '' 's/va("%s %s %s", Q3_VERSION, PLATFORM_STRING, PRODUCT_DATE )/"ioq3 1.36 oracle"/' qcommon/common.c
sed -i '' 's/^intptr_t SV_GameSystemCalls(/intptr_t SV_GameSystemCalls(intptr_t *);\nintptr_t real_game_calls(/' server/sv_game.c
sed -i '' 's/^void Sys_SendPacket(/void unused_send(/' qcommon/net_ip.c
sed -i '' 's/^void CL_PacketEvent(/void unused_packet(/' null/null_client.c
perl -0pi -e 's/^int Sys_Milliseconds/int unused_ms/m; s/^qboolean Sys_RandomBytes/qboolean unused_random/m; s/^void Sys_Sleep/void unused_sleep/m; s/^(char ?\*\s*)Sys_(\w*Home\w*Path|SteamPath|GogPath|MicrosoftStorePath)\(/$1unused_$2(/mg; s/^qboolean Sys_MigrateToXDG/qboolean unused_xdg/m' sys/sys_unix.c
# float to int as x86 and WebAssembly do it: towards zero
cat > ftol.h <<'END'
static inline int qb_ftol(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? (int)v : (int)0x80000000; }
END
sed -i '' 's/#define Q_ftol lrintf/#define Q_ftol qb_ftol/' qcommon/q_shared.h
grep -q 'Q_ftol qb_ftol' qcommon/q_shared.h
flags=(${=ORACLE_FLAGS:--O2} -DNDEBUG -DDEDICATED -DBOTLIB -DNO_GZIP -DUSE_VOIP -DPRODUCT_VERSION='"1.36"' -std=gnu99
  -fno-strict-aliasing -fwrapv -ffp-contract=off -ftrivial-auto-var-init=zero -w -Dsin=musl_sin -Dcos=musl_cos -Datan2=musl_atan2 -Datan=musl_atan
  -Dtime=oracle_time_fn -Dlocaltime=gmtime -DSys_SendPacket=oracle_send -DCL_PacketEvent=oracle_client_packet -Imusl -Ithirdparty/zlib-1.3.1)
rm -rf obj; mkdir obj
sed -i '' 's/oracle_time(time_t/oracle_time_fn(time_t/' oracle/oracle.c
files=(qcommon/{cm_load,cm_patch,cm_polylib,cm_test,cm_trace,cmd,common,cvar,files,ioapi,unzip,huffman,md4,md5,msg,net_chan,net_ip,q_math,q_shared,vm,vm_interpreted}.c
  server/sv_{bot,ccmds,client,game,init,main,net_chan,snapshot,world}.c botlib/{l_,be_}*.c null/*.c sys/sys_unix.c oracle/oracle.c musl/*.c
  thirdparty/zlib-1.3.1/{adler32,crc32,inffast,inflate,inftrees,zutil}.c)
for f in $files; do
  extra=(-Drand=oracle_rand -Dsrand=oracle_srand); [[ $f == botlib/* ]] && extra=(-Drand=oracle_bot_rand); [[ $f == server/sv_game.c ]] && extra+=(-DCvar_Register=oracle_register)
  clang $flags $extra -include $out/src/ftol.h -include stdlib.h -include time.h -include math.h -c $f -o obj/${f//\//_}.o &
done
wait
clang obj/*.o -o $out/oracle -lm
if [[ $2 == fixtures ]]; then
  # play BASE SCRIPT...: every script on its own home folder
  play() {
    local base=$1 s to; shift
    for s in $@; do
      to=$here/fixtures/${${s#$here/scripts/}:h}; mkdir -p $to
      rm -rf $out/home; mkdir $out/home; $out/oracle $s $base $out/home > $to/${s:t} 2> $out/${s:t:r}.console
      cp $out/home/handles.txt $to/handles.txt
    done
  }
  play $out/base $here/scripts/*.txt
  play $out/base $here/scripts/more/*.txt
  # events and scripts recorded by C, and played back; pointers in the recording are cleared
  mkdir -p $here/fixtures/journal; rm -rf $out/home; mkdir $out/home
  for s in record replay; do
    $out/oracle $here/scripts/journal/$s.txt $out/base $out/home > $here/fixtures/journal/$s.txt 2> $out/$s.console
    [[ $s == record ]] && cp $out/home/baseoa/journal*.dat $here/fixtures/journal/
  done
  perl -0777 -i -ne 'while (length) { my $h = substr($_, 0, 32, ""); my $n = unpack("V", substr($h, 16, 4)); print substr($h, 0, 20), "\0" x 12, substr($_, 0, $n, ""); }' $here/fixtures/journal/journal.dat
  # the same content under the stock game programs
  for set in stock:QVM_DIR arena:TEAM_ARENA_QVM_DIR; do
    base=$out/base-${set%:*}; rm -rf $base; mkdir -p $base/baseoa/vm
    ln -s $arena/baseoa/{pak0,pak1-maps,pak6-misc,pak6-patch085,pak6-patch088}.pk3 $base/baseoa/
    cp $(path_of ${set#*:})/qagame.qvm $base/baseoa/vm/
    play $base $here/scripts/${set%:*}/*.txt
  done
fi
