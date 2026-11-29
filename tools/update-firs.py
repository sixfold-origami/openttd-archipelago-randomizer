#!/usr/bin/env python3
"""Downloads the newest FIRS release from OpenTTD's content service into game/media/newgrf/.

FIRS is GPL-2.0 and ships with the game so that FIRS seeds work without a separate download. This asks the
content server (the same one the game's Online Content window uses) for the newest FIRS version that
allows new games, then fetches it from the HTTP mirror.
Usage: tools/update-firs.py
"""

import io
import socket
import struct
import sys
import tarfile
import urllib.request
from pathlib import Path

CONTENT_SERVER = ("content.openttd.org", 3978)
CONTENT_MIRROR = "https://binaries.openttd.org/bananas"
CONTENT_TYPE_NEWGRF = 2
PACKET_CLIENT_INFO_EXTID = 2
PACKET_SERVER_INFO = 4
FIRS_UNIQUE_ID = 0xF125_0009  # BaNaNaS lists FIRS 5 as "f1250009".
OUTPUT_DIR = Path(__file__).resolve().parent.parent / "game" / "media" / "newgrf"


def query_content_info():
    """Ask the content server about FIRS and return (content id, name, version, filesize)."""
    payload = struct.pack("<BBI", 1, CONTENT_TYPE_NEWGRF, FIRS_UNIQUE_ID)
    packet = struct.pack("<HB", len(payload) + 3, PACKET_CLIENT_INFO_EXTID) + payload
    with socket.create_connection(CONTENT_SERVER, timeout=30) as sock:
        sock.sendall(packet)
        header = sock.recv(3, socket.MSG_WAITALL)
        size, kind = struct.unpack("<HB", header)
        body = b""
        while len(body) < size - 3:
            body += sock.recv(size - 3 - len(body))
    if kind != PACKET_SERVER_INFO:
        raise RuntimeError(f"unexpected reply type {kind}")

    _, content_id, filesize = struct.unpack_from("<BII", body, 0)
    offset = 9
    strings = []
    for _ in range(4):  # name, version, url, description
        end = body.index(b"\0", offset)
        strings.append(body[offset:end].decode("utf-8", "replace"))
        offset = end + 1
    return content_id, strings[0], strings[1], filesize


def download(content_id):
    """Fetch a content file from the HTTP mirror; returns the file name and gzipped tar bytes."""
    request = urllib.request.Request(CONTENT_MIRROR, data=f"{content_id}\n".encode(), method="POST",
                                     headers={"Content-Type": "text/plain", "User-Agent": "OpenTTD-Archipelago-tools"})
    with urllib.request.urlopen(request, timeout=60) as response:
        line = response.read().decode().strip().splitlines()[0]
    # The mirror answers "id,type,filesize,url".
    url = line.split(",")[3]
    filename = url.rsplit("/", 1)[-1]
    with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "OpenTTD-Archipelago-tools"}), timeout=300) as response:
        return filename, response.read()


def main() -> int:
    content_id, name, version, filesize = query_content_info()
    print(f"{name} {version} (content id {content_id}, {filesize} bytes)")
    filename, data = download(content_id)

    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    for old in OUTPUT_DIR.glob("firs*"):
        old.unlink()
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as tar:
        members = [m for m in tar.getmembers() if m.isfile() and (m.name.endswith(".grf") or m.name.lower().endswith(("license.txt", "readme.txt", "changelog.txt")))]
        for member in members:
            target = OUTPUT_DIR / Path(member.name).name.lower().replace("license", "firs-license").replace("readme", "firs-readme").replace("changelog", "firs-changelog")
            if member.name.endswith(".grf"):
                target = OUTPUT_DIR / "firs.grf"
            target.write_bytes(tar.extractfile(member).read())
            print(f"wrote {target}")
    (OUTPUT_DIR / "firs-version.txt").write_text(f"{name} {version}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
