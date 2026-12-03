#!/usr/bin/env bash
# Runs a headless game for each climate, with and without each FIRS economy, and writes its engine and cargo
# data as JSON.
#
# The game runs with a throwaway home directory so the user's own OpenTTD config is never read or written.
# Usage: tools/dump-game-data.sh <openttd binary> <baseset dir> <output dir>
set -euo pipefail

binary="$(realpath "${1:?usage: $0 <openttd binary> <baseset dir> <output dir>}")"
baseset="$(realpath "${2:?missing baseset dir}")"
outdir="$(realpath -m "${3:?missing output dir}")"
mkdir -p "$outdir"

work="$(mktemp -d)"
trap '/usr/bin/rm -rf "$work"' EXIT

firs="$(dirname "$(realpath "$0")")/../game/media/newgrf/firs.grf"
personal=openttd-archipelago

# One run per configuration: "<landscape>" for vanilla, "<landscape>_firs_<economy>" with FIRS.
configs=()
for landscape in temperate arctic tropic toyland; do
	configs+=("$landscape")
	# FIRS does not support Toyland.
	if [[ "$landscape" != toyland ]]; then
		for economy in 0 1 2 3 4; do configs+=("${landscape}_firs_${economy}"); done
	fi
done

for config in "${configs[@]}"; do
	landscape="${config%%_*}"
	# Remove the previous export so a game that fails to write cannot pass off the old file as new.
	/usr/bin/rm -f "$outdir/$config.json"
	home="$work/$config"
	mkdir -p "$home/data/$personal/baseset" "$home/data/$personal/scripts" "$home/data/$personal/newgrf" "$home/config/$personal"
	ln -s "$baseset"/* "$home/data/$personal/baseset/"
	newgrf_section=""
	if [[ "$config" == *_firs_* ]]; then
		ln -s "$firs" "$home/data/$personal/newgrf/firs.grf"
		newgrf_section=$'[newgrf]\nfirs.grf = '"${config##*_}"
	fi
	cat > "$home/data/$personal/scripts/game_start.scr" <<SCR
ap_dump_game_data $outdir/$config.json
quit
SCR
	cat > "$home/config/$personal/openttd.cfg" <<CFG
[misc]
language = english.lng
[game_creation]
landscape = $landscape
map_x = 6
map_y = 6
$newgrf_section
CFG
	HOME="$home" XDG_DATA_HOME="$home/data" XDG_CONFIG_HOME="$home/config" \
		timeout 120 "$binary" -D -c "$home/config/$personal/openttd.cfg" -x > "$home/log.txt" 2>&1 || true
	if [[ ! -s "$outdir/$config.json" ]]; then
		echo "no data written for $config; game log follows" >&2
		cat "$home/log.txt" >&2
		exit 1
	fi
	echo "wrote $outdir/$config.json"
done
