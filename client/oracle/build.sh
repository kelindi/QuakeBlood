#!/bin/zsh
# Builds the C oracles from copies of the unmodified client sources and (with "fixture") rewrites
# the committed expected output.
#   client/oracle/build.sh OUTDIR [fixture]
set -e
here=${0:A:h}; root=${here:h:h}; out=${1:?output directory}; mkdir -p $out/src; out=${out:A}
code=$root/.reference/ioq3/code
rm -rf $out/src; mkdir -p $out/src
cp -R $code/{client,qcommon,sys,renderercommon,ui,cgame,game,botlib} $out/src/
cp $here/*.c $here/*.h(N) $out/src/client/
flags=(-O2 -std=gnu99 -fno-strict-aliasing -ffp-contract=off -w -DARCH_STRING='"arm64"' -DPRODUCT_VERSION='"oracle"' -I$out/src/client -I$out/src/qcommon)
clang $flags $out/src/client/cin_oracle.c $out/src/qcommon/q_shared.c $out/src/qcommon/q_math.c -o $out/cin_oracle -lm
clang $flags $out/src/client/parse_oracle.c $out/src/qcommon/{msg,huffman,q_shared,q_math}.c -o $out/parse_oracle -lm
clang $flags $out/src/client/avi_oracle.c $out/src/qcommon/{q_shared,q_math}.c -o $out/avi_oracle -lm
clang $flags $out/src/client/{keys_oracle,cl_input,cl_keys}.c $out/src/qcommon/{cmd,cvar,q_shared,q_math}.c -o $out/keys_oracle -lm
if [[ $2 == fixture ]]; then
  python3 -I $here/keys.py > $here/keys.script; $out/keys_oracle $here/keys.script > $here/keys.txt
  $out/avi_oracle $here/jpeg.avi 1 1; $out/avi_oracle $here/raw.avi 0 0
  # zz-extra.pk3 is a made-up archive for the download tests: botfiles/rnd.c from OpenArena and two files of its own.
  data=$root/.reference/openarena/data/openarena-0.8.8
  mkdir -p $out/demos
  for p in baseoa/pak6-misc baseoa/pak6-patch088 missionpack/mp-pak0; do unzip -oqj $data/$p.pk3 'demos/*' -d $out/demos; done
  for d in $out/demos/*.dm_*; do $out/parse_oracle $d > $here/${d:t}.txt; done
  for n in 1 2 3 4; do $out/cin_oracle make $n $here/random$n.roq; $out/cin_oracle run $here/random$n.roq > $here/random$n.txt; done
  mkdir -p $out/pak
  unzip -oqj $root/.reference/openarena/data/openarena-0.8.8/baseoa/pak6-misc.pk3 video/idlogo.RoQ -d $out/pak
  $out/cin_oracle run $out/pak/idlogo.RoQ > $here/idlogo.txt
fi
