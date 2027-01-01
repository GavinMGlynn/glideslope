#!/usr/bin/env bash
# release_files.sh - gather a release's files from the packages' artifacts.
#
#   tools/release_files.sh DOWNLOADED VERSION OUT
#
# DOWNLOADED is where package.yml's artifacts were downloaded, one directory
# each; OUT, which must not exist, is made holding the release's files and
# nothing else: the four packages of VERSION, and SHA256SUMS naming all four.
# Each package must be there once, with its .sha256 beside it, and match it.
# Anything short of that is refused and OUT is not left behind: a release
# with three of its files is not a release.
#
# Exit: 0 gathered, 1 refused and why, 2 misused.

set -euo pipefail

if [ $# -ne 3 ] || [ ! -d "$1" ] || [ -z "$2" ]; then
    echo "usage: release_files.sh DOWNLOADED VERSION OUT" >&2
    exit 2
fi
downloaded=$1
version=$2
out=$3
if [ -e "$out" ]; then
    echo "release_files: $out is already there" >&2
    exit 2
fi

making=$(mktemp -d)
trap 'rm -rf "$making"' EXIT

refuse() {
    echo "release_files: $1" >&2
    exit 1
}

sum_of() {
    if command -v sha256sum > /dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1
}

for name in \
    "glideslope-$version-linux-x86_64.tar.gz" \
    "glideslope-$version-x86_64.AppImage" \
    "glideslope-$version-macos-arm64.tar.gz" \
    "glideslope-$version-windows-x64.zip"; do
    found=$(find "$downloaded" -type f -name "$name")
    [ -n "$found" ] || refuse "no $name among the packages"
    [ "$(printf '%s\n' "$found" | wc -l)" -eq 1 ] || refuse "$name is there more than once"
    [ -f "$found.sha256" ] || refuse "$name has no .sha256 beside it"
    said=$(tr 'A-F' 'a-f' < "$found.sha256" | grep -oE '^[0-9a-f]{64}') \
        || refuse "$name.sha256 does not begin with a SHA-256"
    is=$(sum_of "$found")
    [ "$is" = "$said" ] || refuse "$name is $is, and its .sha256 says $said"
    cp "$found" "$making/$name"
    printf '%s  %s\n' "$is" "$name" >> "$making/SHA256SUMS"
done

# Filled beside OUT and then renamed to it, so that OUT is whole or not there.
chmod +x "$making"/*.AppImage
mkdir -p "$(dirname "$out")"
filling=$(mktemp -d "$(dirname "$out")/.release-XXXXXX")
trap 'rm -rf "$making" "$filling"' EXIT
cp -p "$making"/* "$filling"/
chmod 755 "$filling"
mv "$filling" "$out"
cat "$out/SHA256SUMS"
