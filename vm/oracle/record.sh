#!/bin/sh
# Records the traces that replay_tests.blood checks, from the oracle that build.sh made in OUTDIR.
#   sh vm/oracle/record.sh OUTDIR FRAMES DEST
# DEST/<set>_<module>.trace.gz, for the stock game, Team Arena and OpenArena's four releases.
# OpenArena's files stand in for the original game's data.
set -eu
out=$1 frames=$2 dest=$3
ref=$(cd "$(dirname "$0")/../../.reference" && pwd)
paks=$ref/openarena/data/openarena-0.8.8
data=$out/data
if [ ! -d "$data" ]; then
	mkdir -p "$data/base" "$data/ta"
	for p in pak0 pak1-maps pak2-players pak6-patch088; do
		unzip -qoC "$paks/baseoa/$p.pk3" '*.cfg' '*.skin' '*.txt' '*.arena' 'botfiles/*' 'models/players/sarge/*' maps/oa_dm1.bsp -d "$data/base" 2>/dev/null || [ $? = 11 ]
	done
	cp -R "$data/base/" "$data/ta"
	unzip -qoC "$paks/missionpack/mp-pak0.pk3" '*.cfg' '*.skin' '*.txt' '*.arena' 'ui/*' 'scripts/*' -d "$data/ta" 2>/dev/null || [ $? = 11 ]
	# Team Arena's own characters are not free; sarge stands in for them too.
	mkdir -p "$data/qvm" "$data/ta/models/players/heads"
	for c in james janet sergei kyonshi; do
		mkdir -p "$data/ta/models/players/$c" "$data/ta/models/players/heads/$c"
		cp -R "$data/base/models/players/sarge/" "$data/ta/models/players/$c"
		cp -R "$data/base/models/players/sarge/" "$data/ta/models/players/heads/$c"
	done
	for p in baseoa/pak0 baseoa/pak6-patch085 baseoa/pak6-patch088 missionpack/mp-pak0; do
		unzip -qo "$paks/$p.pk3" 'vm/*' -d "$data/qvm/$(basename $p)"
	done
fi
mkdir -p "$dest"
rm -f "$dest"/*.gz
one() { # set, data, modules, game type
	mkdir -p "$out/one"
	"$out/oracle" record "$data/$2" "$3" oa_dm1 "$frames" "$out/one" "$4"
	for m in qagame cgame ui; do mv "$out/one/$m.trace" "$dest/$1_$m.trace"; done
}
one q3 base "$ref/build/Release/baseq3/vm" 0
one ta ta "$ref/build/Release/missionpack/vm" 3
one oa081 base "$data/qvm/pak0/vm" 0
one oa085 base "$data/qvm/pak6-patch085/vm" 0
one oa088 base "$data/qvm/pak6-patch088/vm" 0
one oata ta "$data/qvm/mp-pak0/vm" 3
for v in 1 2; do
	"$out/oracle" synth $v "$dest/synth$v.qvm" "$dest/synth$v.trace"
done
QB_ROUND=1 "$out/oracle" synth 2 "$out/one/synth.qvm" "$dest/synth_round.trace"

# A symbol file: q3asm's link of the stock qagame again, with -m.
game=$ref/build/Release/baseq3/vm/qagame.qvm
link=$(grep -o "[^ ]*/q3asm -o $game .*" "$ref/build/build.ninja" | head -1 | sed 's/ &&.*//')
sh -c "$(echo "$link" | sed "s|-o $game|-m -o $out/one/qagame.qvm|")" > /dev/null
cmp "$out/one/qagame.qvm" "$game"
cp "$out/one/qagame.map" "$dest/q3_qagame.map"
"$out/oracle_debug" profile "$game" "$dest/q3_qagame.trace" "$dest/q3_qagame.map" > "$dest/q3_qagame.vmprofile"
gzip -9nf "$dest"/*
