#!/usr/bin/env bash
# Downloads OpenGFX, the free base graphics, into a directory so release builds run without other downloads.
#
# Usage: tools/fetch-opengfx.sh <directory>
set -euo pipefail

opengfx_version=8.0
dir="${1:?usage: $0 <directory>}"
mkdir -p "$dir"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
curl -sfL -o "$tmp/opengfx.zip" "https://cdn.openttd.org/opengfx-releases/$opengfx_version/opengfx-$opengfx_version-all.zip"
if command -v unzip > /dev/null; then
	unzip -oq "$tmp/opengfx.zip" -d "$dir"
else
	# Git Bash on Windows has no unzip.
	python -m zipfile -e "$tmp/opengfx.zip" "$dir"
fi
echo "OpenGFX $opengfx_version in $dir"
