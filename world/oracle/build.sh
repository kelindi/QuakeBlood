#!/bin/sh
# Builds the C oracle from the reference sources and rewrites the fixtures beside this file.
# usage: world/oracle/build.sh WORK_DIR REFERENCE_CODE_DIR SAMPLE_DIR EXPANSION_DIR
# SAMPLE_DIR holds maps/ and models/ unpacked from every pk3 in the sample game's base folder,
# EXPANSION_DIR the models/ of its expansion folder.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$1; ref=$2; data=$3; expansion=$4
mkdir -p "$work"
for d in renderergl2 renderercommon qcommon; do rm -rf "$work/$d"; cp -R "$ref/$d" "$work/$d"; done
# The C code adds up tangents through 16-bit indices, which wrap on models with more than 65536
# vertices over all frames. This port has 32-bit indices, so the comparison does too.
sed -i "" "s/typedef unsigned short glIndex_t/typedef unsigned int glIndex_t/" "$work/renderergl2/tr_local.h"
sdl=$(ls -d "$ref"/thirdparty/SDL2-*/include | head -1)
# C compares the pixels of a high-range lightmap with the size of the whole file, header included,
# and so refuses every proper file. This port counts only the pixels.
sed -i "" "s/(int)(end - hdrLightmap) != tr.lightmapSize \* tr.lightmapSize \* 12/(int)(end - p) != tr.lightmapSize * tr.lightmapSize * 12/" "$work/renderergl2/tr_bsp.c"
grep -q "end - p) != tr.lightmapSize" "$work/renderergl2/tr_bsp.c"
cp "$here/oracle.c" "$here/oracle_stubs.h" "$here/oracle_scenes.h" "$work/renderergl2/"
cd "$work/renderergl2"
rm -f ../*.o
flags="-O1 -DNDEBUG -ffp-contract=off -w -I$sdl"
for f in tr_bsp tr_curve tr_world tr_light tr_marks tr_model tr_mesh tr_main tr_scene tr_model_iqm tr_extramath tr_surface tr_sky tr_animation oracle; do
    clang $flags -c $f.c -o ../$f.o
done
clang $flags -c ../qcommon/q_math.c -o ../q_math.o
clang $flags -c ../qcommon/q_shared.c -o ../q_shared.o
cd "$work"
clang *.o -o oracle
mkdir -p "$here/models"
clang -O1 -w "$here/make_models.c" -o make_models
./make_models "$here/models"
(cd "$data" && ls maps/*.bsp | sed 's,maps/,,;s,\.bsp$,,' | sort) > maps.lst
./oracle "$data" maps $(cat maps.lst) > "$here/maps.txt"
(cd "$data" && find models -name '*.md3' | grep -v '_[12]\.md3$' | sort) > models.lst
./oracle "$data" models < models.lst > "$here/models.txt"
(cd "$expansion" && find models -name '*.md3' | grep -v '_[12]\.md3$' | sort) > expansion.lst
./oracle "$expansion" models < expansion.lst > "$here/expansion.txt"
./oracle "$data" effects > "$here/effects.txt"
./oracle "$data" skeletons "$here/models" > "$here/skeletons.txt"
./oracle "$data" settings "$here/models" < "$here/settings.lst" > "$here/settings.txt"
wc "$here"/*.txt
