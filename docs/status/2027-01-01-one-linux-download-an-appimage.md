# One Linux download for every distribution: an AppImage

**What now works.** The Linux package is also one file,
`glideslope-<version>-x86_64.AppImage`: the tarball's folder, unchanged,
inside a read-only image that mounts itself when it is run. The file runs the
client; `... cli` and `... server` run the other two programs with the
arguments after. The package workflow makes it from the tarball and runs it as
one file on stock Rocky Linux 9 and Ubuntu 24.04 containers: every check the
tarball has, through the one file. It runs twice: first extracted on the
untouched image, then mounted, as a desktop runs it.

**Not shown.**
- **Rocky's desktop is not confirmed to have FUSE 3.** The image mounts with
  `fusermount3`. Ubuntu's desktop ships it by default and libfuse2 is not
  needed; nobody here has opened a fresh Rocky 9 Workstation to see. Where it
  is missing: `dnf install fuse3`, or run the file with
  `--appimage-extract-and-run`. For the mounted run, CI's containers are
  given `/dev/fuse` and `fuse3`, since a stock container has neither.
- **No desktop has opened it** from a file manager or a browser download.
  The `.desktop` entry and the icon are inside it, but no desktop
  integration was tried.
- **The client's frame from the AppImage is not drawn under gdb**, as the
  tarball's is. The runtime runs the client as its child after mounting, so
  gdb would only see the runtime. A crash there would show no stacks; the
  tarball's run of the same client, in the same container image, keeps the
  stacks.
- **No Flatpak.** The item asked for one or the other, and one file that
  needs no runtime installed answers "one file runs" better.

## How

- **`tools/make_appimage.sh TARBALL`** unpacks the tarball into an AppDir as
  `glideslope/`, adds `AppRun`, the `.desktop` entry, the icon and the
  runtime's licence, and runs appimagetool. It writes the AppImage and its
  `.sha256` beside the tarball.
- **Nothing in the programs changed.** They find `data/` beside themselves
  (`/proc/self/exe`), and their cache is under `XDG_CACHE_HOME`, so a
  read-only image is no different to them.
- **The tools are pinned by URL and SHA-256**: appimagetool 1.9.1
  (`ed4ce84f…`) and the static type-2 runtime 20251108 (`2fca8b44…`). Both
  hashes match GitHub's own digests for the release assets. The runtime is
  passed with `--runtime-file`, so appimagetool does not fetch its moving
  "continuous" build. The runtime is linked statically against FUSE 3, so no
  libfuse2 is needed. appimagetool is itself an AppImage, and is run
  extracted, so it works in a container without FUSE.
- **The runtime's licence travels in the image**, as
  `licenses/AppImage-runtime.txt`. It is the runtime's LICENSE at the pinned
  release: MIT, naming the libraries linked into it (musl, libfuse under
  LGPL-2.1, squashfuse, zstd, zlib).
- **The icon is our own**: an aircraft on the approach path to a runway, an
  SVG written here.
- **`tools/check_linux_package.sh tarball|appimage FILE [FRAME]`** is the
  run-elsewhere checks moved out of `package.yml`, so both forms run the same
  checks and a development machine can run them too:
  - the SHA-256;
  - the version;
  - the aircraft data and the five-minute selftest;
  - a DEM download giving 6.234 m at Sydney airport;
  - the weather;
  - the licences;
  - a frame.

  For the AppImage it first runs the file extracted, with no FUSE, then
  `IMAGE`, `IMAGE cli` and `IMAGE server --version`. Every later check goes
  through wrappers that run the one file. Its cache is the default one under
  an empty `XDG_CACHE_HOME`, and must be found there afterwards.
- **package.yml**: the Rocky 9 build job makes the AppImage after cpack and
  uploads it. A new job, `linux-appimage-elsewhere`, runs it on both stock
  images:
  - first untouched: `APPIMAGE_EXTRACT_AND_RUN=1`, every check but the
    frame, after confirming that the image has no `fusermount3`;
  - then mounted: `--device /dev/fuse` and `fuse3` installed, every check and
    the frame. ci.yml's
  `changes` filter now counts the new files as the build, so changing them
  runs the package workflow.

## Verification

On this machine (Rocky 10, WSL), from a fresh `cpack --preset linux-release`
of this branch:

| Check | Result |
| --- | --- |
| Tarball, `check_linux_package.sh tarball` | passed |
| AppImage (185 MB; the tarball is 217 MB), `check_linux_package.sh appimage` | passed, mounted through `fusermount3` |
| Selftest hash, both forms | `a94a3d8df2f6923b` |
| Height at Sydney airport, both forms | 6.234 m |
| Weather | fetched, both forms |
| Client headless on Vulkan from the mounted AppImage | drew its frame: HUD, attribution and Sydney's weather |
| AppImage with `fusermount3` off the PATH | refused, with the runtime's own advice |
| The same, with `APPIMAGE_EXTRACT_AND_RUN=1` | ran |
| The whole AppImage check, extracted (`APPIMAGE_EXTRACT_AND_RUN=1`) | passed |

On CI: the package workflow in pull request #607's full run, whose green
"CI passed" lands it. Its tarball and AppImage jobs on
`rockylinux/rockylinux:9` and `ubuntu:24.04`, each with a frame. The run's id
is recorded on the pull request.

**Seen failing**, each introduced, watched fail, and reverted:

| Deliberate bug | How it failed |
| --- | --- |
| `AppRun` sends `server` to the cli | `server --version expected 'glideslope_server 0.1.0'` |
| `AppRun` keeps the cache inside the image (`GLIDESLOPE_CACHE=$here/cache`) | the height failed on the read-only image |
| `data/` left out of the image | JSBSim could not open `…/glideslope/data/jsbsim/aircraft/c172p/c172p.xml` |
| The runtime's pinned SHA-256 changed by one digit | `make_appimage: … is not the file pinned` |
| The runtime's licence left out | `no licenses/AppImage-runtime.txt` |
| The cache-in-image bug again, run extracted (where the copy is writable, so the height works) | `the AppImage kept no cache under XDG_CACHE_HOME/glideslope` |

**Found on CI, not here**: appimagetool stops without the `file` command
("file command is missing but required", package run 53061144659, dispatched
on this branch). A stock Rocky 9 has no `file`, and this machine has one.
The build job now installs it, and `make_appimage.sh` names each tool it
needs before it starts. With `file` off the PATH it stops: "make_appimage:
needs file".
