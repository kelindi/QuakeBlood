#!/bin/sh
# Rebuilds the C oracle and its fixtures from unmodified ioquake3 and OpenArena's bot files.
#   sh bot/oracle/build.sh                      (from the root of the repository)
#   ONLY="chat" FULL=1 OUT=/some/folder sh bot/oracle/build.sh    to see whole transcripts
#   ONLY="library" FULL=1 GAMES=21 ...          for games 21 to 40
#   ONLY="maps" FULL=1 MAP=oa_dm1 ...           for one map; the others are listed in fixtures/maps.txt
# "maps" needs the maps that aas/oracle/unpack.sh puts in out/aas-maps.
# Sources are copied to a temporary folder first; nothing is written next to them.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=${REFERENCE:-$here/../../.reference}
engine=$root/ioq3
arena=$root/openarena/data/openarena-0.8.8
out=${OUT:-$here/fixtures}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export LC_ALL=C
mkdir -p "$tmp/code/botlib" "$tmp/code/qcommon" "$tmp/code/game" "$tmp/base" "$tmp/mission" "$tmp/run"
cp "$engine"/code/botlib/*.[ch] "$tmp/code/botlib/"
cp "$engine"/code/qcommon/*.h "$engine"/code/qcommon/q_shared.c "$engine"/code/qcommon/q_math.c "$tmp/code/qcommon/"
cp "$engine"/code/game/*.h "$tmp/code/game/"
cp "$here"/*.c "$here"/*.h "$tmp/code/botlib/"

# The sample files as the game sees them: later archives win, and missionpack goes over baseoa.
for pak in pak6-misc pak6-patch088; do unzip -qo "$arena/baseoa/$pak.pk3" 'botfiles/*' -d "$tmp/base"; done
cp -R "$tmp/base/botfiles" "$tmp/mission/"
unzip -qo "$arena/missionpack/mp-pak0.pk3" 'botfiles/*' 'ui/*.txt' 'ui/*.h' 'ui/*.menu' -d "$tmp/mission"
for g in base mission; do (cd "$tmp/$g" && find botfiles ui -type f 2>/dev/null | tr A-Z a-z | sort > files.lst); done

cd "$tmp/code/botlib"
# The engine runs as wasm32, where long is 32 bits wide.
for f in l_*.[ch] be_*.[ch] botlib.h; do
  sed -i '' -e 's/unsigned long int/unsigned int/g' -e 's/signed long int/signed int/g' \
    -e 's/long int/int/g' -e 's/(unsigned long) *\([*t]\)/(unsigned int)\1/g' -e 's/labs(/abs(/g' -e 's/%ld/%d/g' "$f"
done
# The weight writer is left out of the engine's build.
sed -i '' -e 's/^#if 0/#if 1/' be_ai_weight.c
cat >> be_ai_chat.c <<'END'
void oracle_dump_chat(int state) {
	if (state) { bot_chatstate_t *cs = BotChatStateFromHandle(state); if (cs && cs->chat) BotDumpInitialChat(cs->chat); return; }
	BotDumpSynonymList(synonyms); BotDumpRandomStringList(randomstrings); BotDumpMatchTemplates(matchtemplates);
	BotDumpReplyChat(replychats);
}
END
cat >> be_ai_weap.c <<'END'
void oracle_write_weapons(FILE *fp) {
	int i;
	for (i = 0; i < weaponconfig->numprojectiles; i++) WriteStructure(fp, &projectileinfo_struct, (char *) &weaponconfig->projectileinfo[i]);
	for (i = 0; i < weaponconfig->numweapons; i++)
		if (weaponconfig->weaponinfo[i].valid) WriteStructure(fp, &weaponinfo_struct, (char *) &weaponconfig->weaponinfo[i]);
}
END
${CC:-clang} -O1 -g -w -ffp-contract=off -fno-fast-math -ftrivial-auto-var-init=zero -fsigned-char -DBOTLIB ${SAN:-} \
  -include "$tmp/code/botlib/musl_rand.h" -o "$tmp/oracle" \
  oracle.c oracle_[!mw]*.c l_script.c l_precomp.c l_struct.c l_libvar.c l_log.c be_interface.c be_ai_char.c be_ai_chat.c be_ai_gen.c \
  be_ai_goal.c be_ai_move.c be_ai_weap.c be_ai_weight.c be_ea.c ../qcommon/q_shared.c ../qcommon/q_math.c -lm
case " ${ONLY:-maps} " in *" maps "*)
  ln -s "${MAPS:-$here/../../out/aas-maps}" "$tmp/base/maps"
  (cd "$tmp/base/maps" && ls *.aas | sed 's|^|maps/|') | sort >> "$tmp/base/files.lst"
  # Navigation and collision for real, in a program of its own.
  cp "$engine"/code/qcommon/cm_*.[ch] "$engine/code/qcommon/md4.c" "$tmp/code/qcommon/"
  ${CC:-clang} -O1 -g -w -ffp-contract=off -fno-fast-math -fno-strict-aliasing -ftrivial-auto-var-init=zero -fsigned-char -DBOTLIB -DMAPS -DNDEBUG ${SAN:-} \
    -include "$tmp/code/botlib/musl_rand.h" -o "$tmp/oracle_maps" \
    oracle.c oracle_maps.c oracle_world.c l_script.c l_precomp.c l_struct.c l_libvar.c l_log.c l_crc.c be_*.c \
    ../qcommon/cm_load.c ../qcommon/cm_trace.c ../qcommon/cm_patch.c ../qcommon/cm_polylib.c ../qcommon/cm_test.c ../qcommon/md4.c \
    ../qcommon/q_shared.c ../qcommon/q_math.c -lm
  cd "$tmp/run"
  "$tmp/oracle_maps" maps "$tmp/base" "$here/data" > "$out/maps.txt" || { echo "maps failed: $?"; exit 1; } ;;
esac
[ "${ONLY:-}" != maps ] || exit 0
cd "$tmp/run"
for what in ${ONLY:-edge basics cases scripts characters weights weapons chat library}; do
  "$tmp/oracle" "$what" "$tmp/base" "$here/data" > "$out/$what.txt" || { echo "$what failed: $?"; exit 1; }
done
for what in ${ONLY:-scripts characters weights weapons chat library}; do
  "$tmp/oracle" "$what" "$tmp/mission" "$here/data" > "$out/mission_$what.txt" || { echo "mission $what failed: $?"; exit 1; }
done
