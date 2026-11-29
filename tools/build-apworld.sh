#!/usr/bin/env bash
# Packs apworld/openttd into an .apworld with Archipelago's own builder, and writes the template options YAML.
#
# The Archipelago checkout must have this world linked or copied into its worlds/ directory. Set
# WORLD_VERSION to stamp a release version into the packed manifest, and PYTHON to choose the interpreter.
# Usage: tools/build-apworld.sh <archipelago checkout> [output dir]
set -euo pipefail

ap="$(realpath "${1:?usage: $0 <archipelago checkout> [output dir]}")"
out="$(realpath -m "${2:-$(dirname "$0")/../build/dist}")"
python="${PYTHON:-$ap/.venv/bin/python}"
manifest="$(realpath "$(dirname "$0")/../apworld/openttd/archipelago.json")"
mkdir -p "$out"

if [[ -n "${WORLD_VERSION:-}" ]]; then
	backup="$(mktemp)"
	cp -f "$manifest" "$backup"
	trap 'cp -f "$backup" "$manifest"; rm -f "$backup"' EXIT
	"$python" - "$manifest" "$WORLD_VERSION" <<'PY'
import json, sys
path, version = sys.argv[1], sys.argv[2]
with open(path) as f:
    data = json.load(f)
data["world_version"] = version
with open(path, "w") as f:
    json.dump(data, f, indent=4)
    f.write("\n")
PY
fi

rm -f "$ap/build/apworlds/openttd.apworld"
# Worlds whose dependencies are missing fail to load and log errors; only this world matters here.
(cd "$ap" && SKIP_REQUIREMENTS_UPDATE=1 "$python" Launcher.py "Build APWorlds" -- "OpenTTD" --skip_open_folder \
	< /dev/null > "$out/build-apworld.log" 2>&1) || true
if [[ ! -f "$ap/build/apworlds/openttd.apworld" ]]; then
	cat "$out/build-apworld.log" >&2
	echo "Archipelago did not produce openttd.apworld" >&2
	exit 1
fi
cp -f "$ap/build/apworlds/openttd.apworld" "$out/openttd.apworld"
echo "wrote $out/openttd.apworld"

(cd "$ap" && SKIP_REQUIREMENTS_UPDATE=1 "$python" - "$out" <<'PY'
import os, shutil, sys, tempfile
import Options
from worlds import AutoWorldRegister  # noqa: F401  (loads every world)

with tempfile.TemporaryDirectory() as folder:
    Options.generate_yaml_templates(folder)
    shutil.copy(os.path.join(folder, "OpenTTD.yaml"), os.path.join(sys.argv[1], "OpenTTD.yaml"))
PY
) > "$out/templates.log" 2>&1 || { cat "$out/templates.log" >&2; exit 1; }
rm -f "$out/build-apworld.log" "$out/templates.log"
echo "wrote $out/OpenTTD.yaml"
