#!/bin/sh
# Rebuilds the fixtures in q/oracle/expected from the C engine. The engine sources are copied to a
# temporary folder first; nothing is written next to them.
#   sh q/oracle/build.sh
# -ffp-contract=off: the port runs as WebAssembly, which has no fused multiply-add.
# -ftrivial-auto-var-init=zero: Huff_Compress can read bytes of its stack buffer it never set.
# The second program is the engine with MAX_WEAPONS 32, to check limits that are not stock.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$(sed -n 's/^pub const C_SOURCE: str = "\(.*\)"$/\1/p' "$here/../paths.blood")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
(cd "$src" && find qcommon renderercommon client server game ui cgame sys botlib -name '*.h' | tar cf - -T -) | tar xf - -C "$tmp"
for f in q_math q_shared msg huffman net_chan net_ip cvar cmd md5; do cp "$src/qcommon/$f.c" "$tmp/qcommon/"; done
cp "$src/client/cl_net_chan.c" "$tmp/client/"
cp "$src/server/sv_net_chan.c" "$tmp/server/"
# bg_public.h has no include guard, and oracle_net.c needs both sides
sed -i '' '1i\
#pragma once
' "$tmp/game/bg_public.h"
cp "$here"/*.c "$here"/*.h "$here/script.txt" "$tmp/qcommon/"

# one FUNCTION FILE: a function's text, from the line that starts its definition to its closing brace
one() { awk -v name="$1" '!p && index($0, name "(") && /^[a-zA-Z]/ && !/;/ { p = 1 } p { print } p && /^}/ { exit }' "$src/$2"; }
common="$src/qcommon/common.c"
{
	echo '#include "oracle.h"'
	echo 'extern cvar_t *con_autochat;'
	for f in Com_StringContains Com_Filter; do one $f qcommon/common.c; done
	sed -n '/^static const char \*completionString;/,/^Com_RandomBytes$/p' "$common"
	echo '*/ /*'
	sed -n '/^Field_CompletePlayerName$/,$p' "$common"
	one Field_Clear qcommon/common.c
} > "$tmp/qcommon/part_common.c"
{
	for f in FS_PathCmp FS_ConvertPath FS_SortFileList FS_FilenameCompletion; do one $f qcommon/files.c; done
	for f in Key_CompleteUnbind Key_CompleteBind; do one $f client/cl_keys.c; done
	one CL_CompleteRcon client/cl_main.c
	one SV_CompleteMapName server/sv_ccmds.c
} > "$tmp/qcommon/part_complete.h"
one SV_ParseCIDRNotation server/sv_ccmds.c > "$tmp/qcommon/part_cidr.h"

cd "$tmp/qcommon"
flags="-w -std=gnu99 -O1 -fno-strict-aliasing -fwrapv -ffp-contract=off -ftrivial-auto-var-init=zero -DLEGACY_PROTOCOL"
build() {
	xcrun clang $flags -DSys_SendPacket=real_SendPacket -Dgetaddrinfo=ora_getaddrinfo -c -o net_ip.o net_ip.c
	xcrun clang $flags -o "$1" net_ip.o q_math.c q_shared.c huffman.c net_chan.c cvar.c cmd.c md5.c part_common.c \
		../client/cl_net_chan.c ../server/sv_net_chan.c \
		oracle.c oracle_msg.c oracle_console.c oracle_text.c oracle_net.c
}
mkdir -p "$here/expected"
build "$tmp/oracle"
for s in tables layout math msg huff net console text complete adr legacy; do "$tmp/oracle" $s > "$here/expected/$s.txt"; done
sed -i '' 's/^\(#define[[:space:]]*MAX_WEAPONS[[:space:]]*\)16/\132/' q_shared.h
grep -q 'MAX_WEAPONS[[:space:]]*32' q_shared.h
build "$tmp/oracle_wide"
for s in layout msg; do "$tmp/oracle_wide" $s > "$here/expected/${s}_wide.txt"; done
