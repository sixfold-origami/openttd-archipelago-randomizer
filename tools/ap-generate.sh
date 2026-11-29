#!/usr/bin/env bash
# Runs Archipelago generation against the YAMLs in a directory and prints only the useful part of the log.
#
# Usage: tools/ap-generate.sh <archipelago checkout> <players dir> [extra Generate.py args...]
set -uo pipefail

ap="$(realpath "${1:?usage: $0 <archipelago checkout> <players dir>}")"
players="$(realpath "${2:?missing players dir}")"
shift 2
log="$(mktemp)"
trap '/usr/bin/rm -f "$log"' EXIT

(cd "$ap" && SKIP_REQUIREMENTS_UPDATE=1 timeout 600 .venv/bin/python Generate.py --player_files_path "$players" "$@" < /dev/null > "$log" 2>&1)
status=$?

# Worlds that fail to import for missing optional dependencies are noise unless it is ours.
python3 - "$log" <<'PY'
import re, sys
text = open(sys.argv[1]).read()
blocks = re.split(r"(?=^Could not load world )", text, flags=re.M)
for block in blocks:
    if block.startswith("Could not load world ") and "openttd" not in block.split("\n", 1)[0]:
        # Keep anything after the import traceback, which belongs to the next log section.
        tail = re.split(r"\n(?=\S)(?!Traceback|ModuleNotFoundError|ImportError)", block.split("\n", 1)[-1], maxsplit=1)
        if len(tail) == 2 and not tail[1].startswith(("Traceback", "Could not")):
            print(tail[1], end="")
        continue
    print(block, end="")
PY
exit $status
