#!/bin/zsh
# usage: stubs.sh OBJECT...   prints C that satisfies whatever the objects leave undefined:
# settings (r_*) become zeroed cvars, everything else a function that stops the program.
nm -u "$@" | grep '^_' | sort -u > ${TMPDIR:-/tmp}/undef.$$
nm -gU "$@" | awk 'NF==3 {print $3}' | sort -u > ${TMPDIR:-/tmp}/def.$$
echo '#include <stdio.h>'
echo '#include <stdlib.h>'
echo 'static long zero_cvar[64];'
comm -23 ${TMPDIR:-/tmp}/undef.$$ ${TMPDIR:-/tmp}/def.$$ | sed 's/^_//' | while read s; do
  # leave the C library alone
  if echo "extern int $s(); int main(){return (int)(long)&$s;}" | clang -w -x c - -o /dev/null 2>/dev/null; then continue; fi
  case $s in
    r_*) echo "void *$s = zero_cvar;" ;;
    *) echo "void $s(void) { fprintf(stderr, \"oracle: $s was called\"); abort(); }" ;;
  esac
done
rm -f ${TMPDIR:-/tmp}/undef.$$ ${TMPDIR:-/tmp}/def.$$
