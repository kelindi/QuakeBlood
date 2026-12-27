#!/bin/sh
# Unpacks the .aas and .bsp files of the sample content into out/aas-maps, where the tests and
# build.sh look for them.
#   sh aas/oracle/unpack.sh        from the repository root
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
content=${CONTENT:-$root/.reference/openarena/data/openarena-0.8.8}
mkdir -p "$root/out/aas-maps"
for pak in "$content"/baseoa/*.pk3; do
	/usr/bin/unzip -qqojC "$pak" 'maps/*.aas' 'maps/*.bsp' -d "$root/out/aas-maps" 2>/dev/null || [ $? -eq 11 ]
done
# Maps without navigation data are of no use here.
for bsp in "$root"/out/aas-maps/*.bsp; do
	[ -f "${bsp%.bsp}.aas" ] || rm "$bsp"
done
