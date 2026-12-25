#!/bin/sh
# Rebuilds the fixtures in q/oracle/expected from the C engine. The engine sources are copied to a
# temporary folder first; nothing is written next to them.
#   sh q/oracle/build.sh
# -ffp-contract=off: the shipped engine is WebAssembly, which has no fused multiply-add.
# -ftrivial-auto-var-init=zero: Huff_Compress can read bytes of its stack buffer it never set.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(sed -n 's/^pub const C_SOURCE: str = "\(.*\)"$/\1/p' "$here/../paths.blood")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/qcommon"
cp "$src"/qcommon/*.h "$tmp/qcommon/"
for f in q_math q_shared msg huffman net_chan cvar cmd; do cp "$src/qcommon/$f.c" "$tmp/qcommon/"; done
awk '/^Com_StringContains/ { p = 1; print "#include \"q_shared.h\"\n/*" } /^Com_FilterPath/ { p = 0 } p' "$src/qcommon/common.c" |
	sed '$d' | sed '$d' | sed '$d' > "$tmp/qcommon/filter.c"
cp "$here"/*.c "$here"/*.h "$here/script.txt" "$tmp/qcommon/"
cd "$tmp/qcommon"
xcrun clang -w -std=gnu99 -O1 -fno-strict-aliasing -fwrapv -ffp-contract=off -ftrivial-auto-var-init=zero \
	-o "$tmp/oracle" q_math.c q_shared.c huffman.c net_chan.c cvar.c cmd.c filter.c \
	oracle.c oracle_msg.c oracle_console.c
mkdir -p "$here/expected"
for s in tables layout math msg huff net console; do "$tmp/oracle" $s > "$here/expected/$s.txt"; done
