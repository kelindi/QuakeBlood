#!/bin/sh
# Builds the QVM oracle from a copy of the reference engine's sources.
#   sh vm/oracle/build.sh OUTDIR
# Makes OUTDIR/oracle (timing), OUTDIR/oracle_count (also counts instructions) and
# OUTDIR/oracle_debug (the interpreter's DEBUG_VM build, for vmprofile and its checks).
#
# Q_ftol becomes a function of qb_round (see oracle.c): the x86 engine truncates, others round.
# Fused multiply-add is off because neither x86 nor WebAssembly uses it here.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$here/../../.reference/ioq3/code
out=$1
rm -rf "$out/src"
mkdir -p "$out/src"
for d in qcommon game cgame ui renderercommon botlib; do cp -R "$src/$d" "$out/src/$d"; done
cp "$here/oracle.c" "$here/synth.h" "$out/src/"
cd "$out/src"
cat > ftol.h <<'END'
extern int qb_round;
static inline int qb_ftol(float v) {
	if (qb_round) return (int)__builtin_rintf(v);
	return v >= -2147483648.0f && v < 2147483648.0f ? (int)v : (int)0x80000000;	/* cvttss2si */
}
END
sed -i '' 's/#define Q_ftol lrintf/#define Q_ftol qb_ftol/' qcommon/q_shared.h
grep -q 'Q_ftol qb_ftol' qcommon/q_shared.h
sed 's/opcode = codeImage\[ programCounter++ \];/opcode = codeImage[ programCounter++ ]; { extern unsigned long long qb_ops[], qb_count; qb_ops[opcode]++; qb_count++; }/' qcommon/vm_interpreted.c > qcommon/vm_counted.c
grep -q qb_count qcommon/vm_counted.c
# For the profile, a function's first instruction is counted in the function instead of its caller.
awk '/profileSymbol = VM_ValueToFunctionSymbol\( vm, programCounter \);/ && !done { print "profileSymbol->profileCount--;"; print; print "profileSymbol->profileCount++;"; done = 1; next } { print }' qcommon/vm_interpreted.c > qcommon/vm_debug.c
grep -q 'profileCount--' qcommon/vm_debug.c
flags="-O3 -std=gnu99 -ffp-contract=off -fno-strict-aliasing -fwrapv -w -DNDEBUG -DBOTLIB -include ftol.h -I."
common="oracle.c qcommon/vm.c qcommon/q_shared.c qcommon/q_math.c botlib/l_precomp.c botlib/l_script.c botlib/l_memory.c"
clang $flags -o ../oracle $common qcommon/vm_interpreted.c -lm
clang $flags -o ../oracle_count $common qcommon/vm_counted.c -lm
clang $flags -DDEBUG_VM -o ../oracle_debug $common qcommon/vm_debug.c -lm
