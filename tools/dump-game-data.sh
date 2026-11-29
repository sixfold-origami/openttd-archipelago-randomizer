#!/usr/bin/env bash
# Runs a headless game for each climate and writes its engine and cargo data as JSON.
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

for landscape in temperate arctic tropic toyland; do
	home="$work/$landscape"
	mkdir -p "$home/data/openttd/baseset" "$home/data/openttd/scripts" "$home/config/openttd"
	ln -s "$baseset"/* "$home/data/openttd/baseset/"
	cat > "$home/data/openttd/scripts/game_start.scr" <<SCR
ap_dump_game_data $outdir/$landscape.json
quit
SCR
	cat > "$home/config/openttd/openttd.cfg" <<CFG
[misc]
language = english.lng
[game_creation]
landscape = $landscape
map_x = 6
map_y = 6
CFG
	HOME="$home" XDG_DATA_HOME="$home/data" XDG_CONFIG_HOME="$home/config" \
		timeout 120 "$binary" -D -c "$home/config/openttd/openttd.cfg" -x > "$home/log.txt" 2>&1 || true
	if [[ ! -s "$outdir/$landscape.json" ]]; then
		echo "no data written for $landscape; game log follows" >&2
		cat "$home/log.txt" >&2
		exit 1
	fi
	echo "wrote $outdir/$landscape.json"
done
