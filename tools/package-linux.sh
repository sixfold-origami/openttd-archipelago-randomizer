#!/usr/bin/env bash
# Builds self-contained Linux releases of the game: a tarball and an AppImage.
#
# Both carry the binary, bundled libraries, languages, OpenGFX and the bundled NewGRFs.
# Extra CMake arguments (such as a vcpkg toolchain) can be passed in CMAKE_ARGS, and the version in VERSION.
# Usage: tools/package-linux.sh [build dir] [output dir]
set -euo pipefail

root="$(realpath "$(dirname "$0")/..")"
build="$(realpath -m "${1:-$root/build/release}")"
out="$(realpath -m "${2:-$root/build/dist}")"
version="${VERSION:-$("$root/tools/release-version.sh")}"
name="openttd-archipelago-$version-linux-x86_64"

# shellcheck disable=SC2086 # CMAKE_ARGS is a list of arguments.
cmake -S "$root/game" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPTION_PACKAGE_DEPENDENCIES=ON \
	${CMAKE_ARGS:-}
cmake --build "$build" --target openttd
"$root/tools/fetch-opengfx.sh" "$build/baseset"

# Packaging dependencies installs a flat, relocatable layout: binary, lib/, lang/, baseset/ and so on.
rm -rf "$build/install" "$build/stage"
# The dependency bundling step names the binary relative to the build directory, so install from there.
# Installing straight into a prefix, rather than "/" plus DESTDIR, matters: newer CMake turns "/" into "".
(cd "$build" && cmake --install . --prefix "$build/install" --strip > "$build/install.log" 2>&1) || {
	cat "$build/install.log" >&2
	grep -n '' "$build/cmake_install.cmake" | sed -n '55,75p' >&2
	exit 1
}
stage="$build/stage/openttd-archipelago"
mkdir -p "$stage"
cp -a "$build/install"/. "$stage"/
# Desktop integration files belong to system installs, not to a relocatable folder.
rm -rf "$stage/usr" "$stage/share"

mkdir -p "$out"
tar -C "$build/stage" -cJf "$out/$name.tar.xz" openttd-archipelago
echo "wrote $out/$name.tar.xz"

# The AppImage is the same folder with a launcher, a desktop entry and an icon.
appdir="$build/AppDir"
rm -rf "$appdir"
cp -a "$stage" "$appdir"
cat > "$appdir/AppRun" <<'APPRUN'
#!/bin/sh
here="$(dirname "$(readlink -f "$0")")"
exec "$here/openttd" "$@"
APPRUN
chmod +x "$appdir/AppRun"
cat > "$appdir/openttd-archipelago.desktop" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=OpenTTD Archipelago
Comment=OpenTTD with an Archipelago multiworld randomizer client
Exec=openttd
Icon=openttd-archipelago
Categories=Game;Simulation;
DESKTOP
cp "$root/game/media/openttd.256.png" "$appdir/openttd-archipelago.png"

appimagetool="${APPIMAGETOOL:-$build/appimagetool}"
if [[ ! -x "$appimagetool" ]]; then
	curl -sfL -o "$appimagetool" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
	chmod +x "$appimagetool"
fi
# Extract-and-run avoids needing FUSE, which containers and CI machines usually lack.
APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 "$appimagetool" --no-appstream "$appdir" "$out/$name.AppImage" > "$build/appimagetool.log" 2>&1 \
	|| { cat "$build/appimagetool.log" >&2; exit 1; }
echo "wrote $out/$name.AppImage"
