#!/bin/sh
# Builds the oracle from the original C sources and rewrites answers.txt.
#   sh aas/oracle/build.sh          from the repository root
#   ORACLE_KEEP=dir sh aas/oracle/build.sh   also keeps the program, as dir/oracle
# Needs Apple clang, the C engine sources, which are copied out first and never built in place, and
# the maps that unpack.sh puts in out/aas-maps.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=${ENGINE_CODE:-$here/../../.reference/ioq3/code}
maps=${MAPS:-$here/../../out/aas-maps}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/aas-oracle.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/qcommon" "$tmp/game"
cp -R "$src/botlib" "$tmp/botlib"
cp "$src"/qcommon/*.h "$src/qcommon/q_shared.c" "$src/qcommon/q_math.c" "$tmp/qcommon/"
cp "$src"/game/*.h "$tmp/game/" 2>/dev/null || :
cp "$here/main.c" "$tmp/botlib/oracle_main.c"
cd "$tmp/botlib"
# No fused multiply-add: the WebAssembly engine has none.
/usr/bin/clang -O1 -ffp-contract=off -fno-strict-aliasing -w -DBOTLIB -DNDEBUG -Drand=oracle_rand \
	-o "$tmp/oracle" *.c ../qcommon/q_shared.c ../qcommon/q_math.c -lm
[ -z "${ORACLE_KEEP:-}" ] || cp "$tmp/oracle" "$ORACLE_KEEP/oracle"
: > "$tmp/answers.txt"
for f in "$maps"/*.aas; do
	map=$(basename "$f" .aas)
	"$tmp/oracle" "$maps" "$map" >> "$tmp/answers.txt"
	"$tmp/oracle" "$maps" "$map" pads >> "$tmp/answers.txt"
	for flags in c co s rco sge; do
		"$tmp/oracle" "$maps" "$map" calc $flags >> "$tmp/answers.txt"
	done
done
mv "$tmp/answers.txt" "$here/answers.txt"
