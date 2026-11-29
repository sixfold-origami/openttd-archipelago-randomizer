#!/usr/bin/env bash
# Moves the vendored OpenTTD in game/ from its recorded upstream release to another one.
#
# The upstream diff between the two release tags is applied with a three-way merge, so local
# changes under game/ are kept and conflicts are left as markers for manual resolution.
# Usage: tools/update-openttd.sh <new-tag>
set -euo pipefail

UPSTREAM_URL="https://github.com/OpenTTD/OpenTTD.git"
ROOT="$(git rev-parse --show-toplevel)"
VERSION_FILE="$ROOT/tools/openttd-upstream-version"

new_tag="${1:?usage: $0 <new-tag>}"
old_tag="$(cat "$VERSION_FILE")"

if [[ "$old_tag" == "$new_tag" ]]; then
	echo "game/ is already at $new_tag"
	exit 0
fi

if ! git -C "$ROOT" diff --quiet HEAD -- game; then
	echo "game/ has uncommitted changes; commit or stash them first" >&2
	exit 1
fi

# Fetch both tags into private refs so the user's tag namespace stays untouched.
for tag in "$old_tag" "$new_tag"; do
	git -C "$ROOT" fetch --no-tags --depth=1 "$UPSTREAM_URL" "refs/tags/$tag:refs/openttd-upstream/$tag"
done

git -C "$ROOT" diff --binary "refs/openttd-upstream/$old_tag" "refs/openttd-upstream/$new_tag" \
	| git -C "$ROOT" apply --3way --index --directory=game

echo "$new_tag" > "$VERSION_FILE"
git -C "$ROOT" add "$VERSION_FILE"
echo "Applied OpenTTD $old_tag -> $new_tag; review, resolve any conflicts, then commit."
