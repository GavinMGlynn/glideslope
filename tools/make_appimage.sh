#!/usr/bin/env bash
# make_appimage.sh - the Linux package as one file: an AppImage made from the
# tarball cpack makes.
#
#   tools/make_appimage.sh build/linux-release/glideslope-VERSION-linux-x86_64.tar.gz
#
# Writes glideslope-VERSION-x86_64.AppImage and its .sha256 beside the tarball.
#
# **Why one file**: the tarball already runs on any distribution with a C
# library as old as Rocky 9's (package.yml builds it there and runs it on stock
# Rocky and Ubuntu), but it is a folder to unpack. The AppImage is the same
# folder, unchanged, inside a read-only image that mounts itself when run:
# the programs find data/ beside themselves and keep their cache under
# XDG_CACHE_HOME, so nothing in them knows the difference. tools/appimage/AppRun
# says how the one file runs each of the three programs.
#
# **Its tools are pinned**, by URL and SHA-256, as every dependency is:
# appimagetool 1.9.1, and the static type-2 runtime 20251108 given to it with
# --runtime-file, so that appimagetool does not fetch the runtime's moving
# "continuous" build. The runtime is linked statically with FUSE 3: the machine
# running the AppImage needs fusermount3 (fuse3, on Ubuntu's desktop by
# default) and no libfuse2. Without FUSE it still runs, extracted:
# APPIMAGE_EXTRACT_AND_RUN=1, or --appimage-extract-and-run.
#
# appimagetool is itself an AppImage, and is run extracted, so this works in a
# container with no FUSE. The downloads are kept in build/downloads/appimage/.

set -euo pipefail

if (($# != 1)); then
    echo "usage: tools/make_appimage.sh PATH/glideslope-VERSION-linux-x86_64.tar.gz" >&2
    exit 2
fi
tarball="$(realpath "$1")"
name="$(basename "$tarball")"
case "$name" in
    glideslope-*-linux-x86_64.tar.gz) ;;
    *) echo "make_appimage: $name is not a glideslope-VERSION-linux-x86_64.tar.gz" >&2; exit 2 ;;
esac
version="${name#glideslope-}"
version="${version%-linux-x86_64.tar.gz}"
for tool in curl file sha256sum tar; do
    # file: appimagetool asks it what each file is, and a stock Rocky 9 has none.
    command -v "$tool" > /dev/null || { echo "make_appimage: needs $tool" >&2; exit 1; }
done
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/.." && pwd)"
out_dir="$(dirname "$tarball")"
out="$out_dir/glideslope-$version-x86_64.AppImage"

tools="$root/build/downloads/appimage"
mkdir -p "$tools"
fetch() {   # fetch NAME URL SHA256
    local file="$tools/$1"
    if [[ ! -f "$file" ]] || ! echo "$3  $file" | sha256sum -c --status; then
        rm -f "$file"
        curl -sSLf --retry 4 -o "$file.part" "$2"
        echo "$3  $file.part" | sha256sum -c --status \
            || { echo "make_appimage: $2 is not the file pinned ($3)" >&2; rm -f "$file.part"; exit 1; }
        mv "$file.part" "$file"
    fi
    chmod +x "$file"
}
fetch appimagetool-1.9.1-x86_64.AppImage \
    https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
    ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
fetch runtime-20251108-x86_64 \
    https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
    2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
appdir="$work/glideslope.AppDir"
mkdir -p "$appdir"
tar xzf "$tarball" -C "$appdir"
unpacked="$appdir/glideslope-$version-linux-x86_64"
[[ -x "$unpacked/glideslope_cli" ]] \
    || { echo "make_appimage: $name has no glideslope-$version-linux-x86_64/glideslope_cli" >&2; exit 1; }
mv "$unpacked" "$appdir/glideslope"
install -m 0755 "$here/appimage/AppRun" "$appdir/AppRun"
install -m 0644 "$here/appimage/glideslope.desktop" "$here/appimage/glideslope.svg" "$appdir/"
# The runtime is in the file too, and its licence - with the libraries linked
# into it - travels with it, as every other's does (runtime-LICENSE.txt is its
# LICENSE at the pinned release).
install -m 0644 "$here/appimage/runtime-LICENSE.txt" "$appdir/glideslope/licenses/AppImage-runtime.txt"

rm -f "$out" "$out.sha256"
ARCH=x86_64 "$tools/appimagetool-1.9.1-x86_64.AppImage" --appimage-extract-and-run \
    --no-appstream --runtime-file "$tools/runtime-20251108-x86_64" "$appdir" "$out"
(cd "$out_dir" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
echo "make_appimage: $out"
