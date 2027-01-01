#!/usr/bin/env python3
"""fetch_sounds.py - the aircraft's recordings fetched again and checked.

    tools/fetch_sounds.py [--check]

Every recording in assets/sound/recordings/sources.txt - name, size, SHA-256,
URL - is fetched from its URL into assets/sound/recordings/NAME and checked
against its size and SHA-256; one that differs is refused and not written.
With --check nothing is fetched: each committed file is held to its pin, and
a file in the directory that no line pins is refused.

The recordings are committed as they were fetched, never changed: what they
are and under which licence is in docs/ASSETS.md, under "The aircraft's
sounds: FlightGear's recordings".
"""

import hashlib
import pathlib
import sys
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
DIR = ROOT / "assets" / "sound" / "recordings"


def pins():
    out = []
    for line in (DIR / "sources.txt").read_text().splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, size, sha, url = line.split()
        out.append((name, int(size), sha, url))
    return out


def main():
    check = sys.argv[1:] == ["--check"]
    if sys.argv[1:] not in ([], ["--check"]):
        sys.exit(__doc__)
    bad = []
    listed = set()
    for name, size, sha, url in pins():
        listed.add(name)
        if check:
            data = (DIR / name).read_bytes() if (DIR / name).exists() else b""
        else:
            request = urllib.request.Request(url, headers={"User-Agent": "glideslope-fetch-sounds"})
            with urllib.request.urlopen(request, timeout=120) as response:
                data = response.read()
        if len(data) != size or hashlib.sha256(data).hexdigest() != sha:
            bad.append(f"{name}: {len(data)} bytes, SHA-256 {hashlib.sha256(data).hexdigest()}, "
                       f"not {size} and {sha}")
            continue
        if not check:
            (DIR / name).write_bytes(data)
    strays = sorted(p.name for p in DIR.iterdir() if p.name != "sources.txt" and p.name not in listed)
    if strays:
        bad.append("not pinned: " + ", ".join(strays))
    for b in bad:
        print("fetch_sounds:", b, file=sys.stderr)
    if bad:
        sys.exit(1)
    print(f"fetch_sounds: {len(listed)} recordings, each as pinned")


if __name__ == "__main__":
    main()
