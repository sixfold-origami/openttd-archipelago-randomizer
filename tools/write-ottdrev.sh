#!/usr/bin/env bash
# Writes game/.ottdrev so the game reports this repository's version instead of "norev0000".
#
# The game's own version detection only looks for a git checkout inside game/, which this repository's
# layout never has. The file is ignored by git; delete it to go back to the default.
# Usage: tools/write-ottdrev.sh <version> [is-release (0 or 1)]
set -euo pipefail

version="${1:?usage: $0 <version> [is-release]}"
is_release="${2:-0}"
root="$(realpath "$(dirname "$0")/..")"

hash="$(git -C "$root" rev-parse HEAD)"
date="$(git -C "$root" log -1 --format=%cd --date=format:%Y%m%d)"
modified=0
if [[ -n "$(git -C "$root" status --porcelain --untracked-files=no)" ]]; then modified=2; fi

# Fields: version, ISO date, modified state, hash, is a tag, is a stable OpenTTD tag (never, for these builds).
printf '%s\t%s\t%s\t%s\t%s\t0\n' "$version" "$date" "$modified" "$hash" "$is_release" > "$root/game/.ottdrev"
echo "game/.ottdrev: $version"
