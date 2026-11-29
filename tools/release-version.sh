#!/usr/bin/env bash
# Prints the version a build should carry.
#
# A tag like v1.2.3 gives "1.2.3"; any other commit gives a description based on the latest such tag.
# Usage: tools/release-version.sh
set -euo pipefail

ref="${GITHUB_REF:-}"
if [[ "$ref" == refs/tags/v* ]]; then
	echo "${ref#refs/tags/v}"
elif description="$(git describe --tags --match 'v*' 2>/dev/null)"; then
	echo "${description#v}"
else
	echo "0.0.0-$(git rev-parse --short HEAD)"
fi
