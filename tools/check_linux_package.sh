#!/usr/bin/env bash
# check_linux_package.sh - does a Linux package run, out of where it was put?
#
#   tools/check_linux_package.sh tarball  PATH/glideslope-VERSION-linux-x86_64.tar.gz [FRAME.bmp]
#   tools/check_linux_package.sh appimage PATH/glideslope-VERSION-x86_64.AppImage   [FRAME.bmp]
#
# package.yml runs it in stock containers of each Linux family, as root, with
# nothing installed; it runs on a development machine too. Each check is the
# program itself, run out of the package - not "cpack exited zero":
#
#   - its SHA-256 file agrees with it;
#   - `glideslope_cli --version` says the version in the file's name;
#   - `glideslope_cli aircraft c172p` (the aircraft data travelled with it) and
#     `glideslope_cli selftest` (five minutes flown out of it);
#   - `glideslope_cli height` at Sydney airport downloads a DEM tile and the
#     geoid into an empty cache through the system's libcurl, and gives
#     6.234 m. A stock Ubuntu container has no libcurl: the program must say
#     so, and then work once it is installed (as root, with apt-get);
#   - the weather, through tools/package_weather.sh: a service that does not
#     answer is a warning and that check skipped, and nothing else is;
#   - the licences of what is linked in travel with it (and, in the AppImage,
#     the runtime's);
#   - all three programs are there, without debugging information;
#   - given FRAME.bmp, the client flies five seconds of the flight screen
#     headless in Sydney's weather, under gdb, on Mesa's lavapipe (installed,
#     as root, with dnf or apt-get), and writes its frame there.
#
# **The AppImage is run as one file**: `IMAGE`, `IMAGE cli` and `IMAGE server`
# each say their own version (tools/appimage/AppRun), and every check above
# goes through `IMAGE cli` and `IMAGE` - mounted, which needs FUSE: package.yml
# gives its containers /dev/fuse and fuse3, which a desktop has and a stock
# container has not. Before that, the image is run with
# --appimage-extract-and-run, which needs no FUSE. Its cache is the default
# one, under XDG_CACHE_HOME (set here to an empty folder), and must be found
# there afterwards: the image is read-only, so nothing may be kept beside the
# programs. Its licences are read from --appimage-extract.
#
# Exit: 0 passed (a skipped weather check says so as a ::warning::), 1 failed,
# 2 misused.

set -euo pipefail

fail() { echo "::error::$*"; exit 1; }

if (($# < 2 || $# > 3)) || [[ "$1" != tarball && "$1" != appimage ]]; then
    echo "usage: tools/check_linux_package.sh tarball|appimage PACKAGE [FRAME.bmp]" >&2
    exit 2
fi
form="$1"
package="$(realpath "$2")"
frame="${3:+$(realpath -m "$3")}"
here="$(cd "$(dirname "$0")" && pwd)"
name="$(basename "$package")"

(cd "$(dirname "$package")" && sha256sum -c "$name.sha256") || fail "$name does not match $name.sha256"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

if [[ "$form" == tarball ]]; then
    version="${name#glideslope-}"; version="${version%-linux-x86_64.tar.gz}"
    tar xzf "$package" -C "$work"
    programs="$work/glideslope-$version-linux-x86_64"
    licences="$programs/licenses"
    export GLIDESLOPE_CACHE="$work/cache"
else
    version="${name#glideslope-}"; version="${version%-x86_64.AppImage}"
    chmod +x "$package"
    said=$("$package" --appimage-extract-and-run cli --version)
    echo "said, extracted with no FUSE: $said"
    [[ "$said" == "glideslope_cli $version" ]] || fail "extracted, expected 'glideslope_cli $version'"
    for program in "" cli server; do
        said=$("$package" ${program:+"$program"} --version)
        echo "said: $said"
        [[ "$said" == "glideslope${program:+_$program} $version" ]] \
            || fail "'${name} $program --version' expected 'glideslope${program:+_$program} $version'"
    done
    # Wrappers named as the tarball's programs, so every check below is the
    # same for both forms and goes through the one file.
    programs="$work/programs"
    mkdir -p "$programs"
    printf '#!/bin/sh\nexec "%s" cli "$@"\n' "$package" > "$programs/glideslope_cli"
    printf '#!/bin/sh\nexec "%s" "$@"\n' "$package" > "$programs/glideslope"
    chmod +x "$programs/glideslope_cli" "$programs/glideslope"
    (cd "$work" && "$package" --appimage-extract > /dev/null)
    licences="$work/squashfs-root/glideslope/licenses"
    unset GLIDESLOPE_CACHE
    export XDG_CACHE_HOME="$work/xdg-cache"
fi

cd "$programs"
said=$(./glideslope_cli --version)
echo "said: $said"
[[ "$said" == "glideslope_cli $version" ]] || fail "expected 'glideslope_cli $version'"
./glideslope_cli aircraft c172p
./glideslope_cli selftest

if ! ./glideslope_cli height -33.9461 151.1772 > "$work/height.txt" 2>&1; then
    cat "$work/height.txt"
    grep -q "install libcurl" "$work/height.txt" || fail "the height failed for another reason"
    command -v apt-get > /dev/null || fail "no libcurl, and no apt-get to install it with"
    apt-get update && apt-get install -y --no-install-recommends libcurl4t64 ca-certificates
    ./glideslope_cli height -33.9461 151.1772 > "$work/height.txt"
fi
cat "$work/height.txt"
h=$(awk '/above sea level/ {print $(NF-1)}' "$work/height.txt")
awk -v h="$h" 'BEGIN { exit !(h > 6.224 && h < 6.244) }' || fail "Sydney airport at $h m, not 6.234 m"
if [[ "$form" == appimage ]]; then
    [[ -n "$(ls -A "$XDG_CACHE_HOME/glideslope" 2>/dev/null)" ]] \
        || fail "the AppImage kept no cache under XDG_CACHE_HOME/glideslope"
fi

"$here/package_weather.sh" cli ./glideslope_cli

expected=(GPL-2.0 JSBSim expat GeographicLib SDL CesiumNative vcpkg/s2geometry vcpkg/openssl)
[[ "$form" == appimage ]] && expected+=(AppImage-runtime)
for licence in "${expected[@]}"; do
    [[ -s "$licences/$licence.txt" ]] || fail "no licenses/$licence.txt"
done
[[ -s "$licences/ASSETS.md" ]] || fail "no licenses/ASSETS.md"
# The programs are beside their licences. Debugging information made the
# download six times the size (CMakeLists.txt takes it out).
for program in glideslope glideslope_cli glideslope_server; do
    [[ -x "$(dirname "$licences")/$program" ]] || fail "no $program to run"
    found=0
    grep -qa '\.debug_info' "$(dirname "$licences")/$program" || found=$?
    case $found in
        0) fail "$program carries debugging information" ;;
        1) ;;
        *) fail "$program could not be read" ;;
    esac
done

[[ -n "$frame" ]] || { echo "check_linux_package: $name runs (no frame asked for)"; exit 0; }
# A frame needs a Vulkan driver, which a machine with a GPU has and a stock
# container does not: Mesa's lavapipe, installed for it. And gdb: the client
# flies under it, so that a crash - one segfault on ubuntu:24.04 in run
# 35336574744, gone when run again - leaves every thread's stack in the log.
# Its status is the client's.
if command -v dnf > /dev/null; then
    grep -q '^minrate=' /etc/dnf/dnf.conf || printf 'minrate=100k\ntimeout=30\n' >> /etc/dnf/dnf.conf
    # Four attempts: with the floor, a container whose every mirror crawls
    # fails where it once waited.
    for attempt in 1 2 3 4; do
        dnf install -y --setopt=install_weak_deps=False mesa-vulkan-drivers vulkan-loader gdb && break
        [[ $attempt == 4 ]] && fail "dnf would not complete in four attempts"
        echo "::warning::dnf attempt $attempt failed; clearing the cache and retrying"
        dnf clean all || true; sleep $((attempt * 15))
    done
else
    apt-get update && apt-get install -y --no-install-recommends mesa-vulkan-drivers libvulkan1 gdb
fi
client=(./glideslope --headless --gpu-driver vulkan --size 640x480 --screen flight
        --weather YSSY --shot-at 600 --shot "$frame")
if [[ "$form" == tarball ]]; then
    "$here/package_weather.sh" frame \
        gdb -q -batch -return-child-result -ex "handle SIGPIPE nostop noprint pass" \
        -ex run -ex "thread apply all bt" --args "${client[@]}"
else
    # Not under gdb: the image's runtime mounts it and runs the client as its
    # child, and ./glideslope here is a script. The tarball's run of the same
    # client, in the same container image, is the one with the stacks.
    "$here/package_weather.sh" frame "${client[@]}"
fi
echo "check_linux_package: $name runs, and drew $frame"
