#!/bin/zsh
# Builds the C oracles from copies of the unmodified client sources and (with "fixture") rewrites
# the committed expected output.
#   client/oracle/build.sh OUTDIR [fixture]
set -e
here=${0:A:h}; root=${here:h:h}; out=${1:?output directory}; mkdir -p $out/src; out=${out:A}
code=.reference/ioq3/code
rm -rf $out/src; mkdir -p $out/src
cp -R $code/{client,qcommon,sys,renderercommon,ui,cgame,game,botlib} $out/src/
cp $here/*.c $here/*.h(N) $out/src/client/
flags=(-O2 -std=gnu99 -fno-strict-aliasing -ffp-contract=off -w -DARCH_STRING='"arm64"' -DPRODUCT_VERSION='"oracle"' -I$out/src/client -I$out/src/qcommon)
clang $flags $out/src/client/cin_oracle.c $out/src/qcommon/q_shared.c $out/src/qcommon/q_math.c -o $out/cin_oracle -lm
if [[ $2 == fixture ]]; then
  for n in 1 2 3 4; do $out/cin_oracle make $n $here/random$n.roq; $out/cin_oracle run $here/random$n.roq > $here/random$n.txt; done
  mkdir -p $out/pak
  unzip -oqj .reference/openarena/data/openarena-0.8.8/baseoa/pak6-misc.pk3 video/idlogo.RoQ -d $out/pak
  $out/cin_oracle run $out/pak/idlogo.RoQ > $here/idlogo.txt
fi
