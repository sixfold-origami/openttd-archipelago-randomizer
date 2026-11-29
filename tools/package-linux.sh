#!/usr/bin/env bash
# Builds a self-contained Linux release of the game: binary, bundled libraries, languages, base graphics
# (with OpenGFX included so it runs out of the box) and the bundled NewGRFs.
#
# Usage: tools/package-linux.sh [build dir] [output dir]
set -euo pipefail

root="$(realpath "$(dirname "$0")/..")"
build="$(realpath -m "${1:-$root/build/release}")"
out="$(realpath -m "${2:-$root/build/dist}")"
opengfx_version=8.0

cmake -S "$root/game" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DOPTION_PACKAGE_DEPENDENCIES=ON \
	-DCMAKE_INSTALL_PREFIX=/ > "$build.configure.log"
cmake --build "$build"

# Packaging dependencies installs a flat, relocatable layout: binary, lib/, lang/, baseset/ and so on.
rm -rf "$build/install" "$build/stage"
# The dependency bundling step names the binary relative to the build directory, so install from there.
(cd "$build" && DESTDIR="$build/install" cmake --install . > /dev/null)
stage="$build/stage/openttd-archipelago"
mkdir -p "$stage"
cp -a "$build/install"/. "$stage"/

mkdir -p "$stage/baseset"
curl -sfL -o "$build/opengfx.zip" "https://cdn.openttd.org/opengfx-releases/$opengfx_version/opengfx-$opengfx_version-all.zip"
unzip -oq "$build/opengfx.zip" -d "$stage/baseset"

mkdir -p "$out"
version="$(git -C "$root" describe --always --dirty)"
archive="$out/openttd-archipelago-$version-linux-x86_64.tar.xz"
tar -C "$build/stage" -cJf "$archive" openttd-archipelago
echo "wrote $archive"
