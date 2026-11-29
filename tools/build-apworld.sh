#!/usr/bin/env bash
# Packs apworld/openttd into an .apworld with Archipelago's own "Build APWorlds" launcher component.
#
# The Archipelago checkout must have this world linked or copied into its worlds/ directory.
# Usage: tools/build-apworld.sh <archipelago checkout> [output dir]
set -euo pipefail

ap="$(realpath "${1:?usage: $0 <archipelago checkout> [output dir]}")"
out="$(realpath -m "${2:-$(dirname "$0")/../build/dist}")"
mkdir -p "$out"

(cd "$ap" && SKIP_REQUIREMENTS_UPDATE=1 .venv/bin/python Launcher.py "Build APWorlds" -- "OpenTTD" < /dev/null > /dev/null 2>&1) || true
if [[ ! -f "$ap/build/apworlds/openttd.apworld" ]]; then
	echo "Archipelago did not produce openttd.apworld" >&2
	exit 1
fi
cp -f "$ap/build/apworlds/openttd.apworld" "$out/openttd.apworld"
echo "wrote $out/openttd.apworld"
