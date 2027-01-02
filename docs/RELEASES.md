# Releases

The downloads are on the
[releases page](https://github.com/GavinMGlynn/glideslope/releases). What each
release holds, and what it does not do, is in its notes:

| Release | Notes |
| --- | --- |
| 1.0.0, the first | [`releases/1.0.0.md`](releases/1.0.0.md) |

(`model-sources-r21588`, on the same page, is no release of the program: it
keeps a copy of source files that aircraft models are made from, for when
FlightGear's server cannot be reached.) Every pull request that
could change the packages builds and runs them too, and keeps them as workflow
artifacts.

## Making one

1. Set the version in `CMakeLists.txt` and write `docs/releases/<version>.md`,
   by pull request.
2. Run the `release` workflow by hand on `main`
   (`gh workflow run release.yml`): it does everything below but the release,
   and keeps the files as the artifact `release-files`.
3. Push the tag `v<version>` on that commit. The workflow refuses a tag that
   is not the project's version, has no notes, or is not on `main`; builds and
   runs the four packages; and puts them, with `SHA256SUMS`, on a **draft**
   release that only the project's owner can see.
4. Read the draft: five files, the four packages and `SHA256SUMS`. Download
   and open them, and publish it as the latest release. Nothing publishes it
   for you. Where the draft could not be made whole the workflow takes it away
   and fails; it refuses a tag that has a release or a draft already.

## What a download is

The `package` workflow (`.github/workflows/package.yml`) builds one package per
platform and keeps it as a workflow artifact:

| Platform | File | Built on |
| --- | --- | --- |
| Linux x86_64 | `glideslope-<version>-linux-x86_64.tar.gz` | Rocky Linux 9, gcc-toolset-14 |
| Linux x86_64, one file | `glideslope-<version>-x86_64.AppImage` | the same tarball, by `tools/make_appimage.sh` |
| macOS arm64 | `glideslope-<version>-macos-arm64.tar.gz` | macOS 15, AppleClang |
| Windows x64 | `glideslope-<version>-windows-x64.zip` | Windows, MSVC |

Each has a `.sha256` file beside it, and unpacks to one folder of the same name
holding the three programs (`glideslope`, `glideslope_cli` and
`glideslope_server`), their `data/`, the licences, `LICENSE` and `README.md`.
Nothing is installed; the programs run from wherever the folder is.

**The AppImage is that same folder as one file**, which mounts itself when run:
`glideslope-<version>-x86_64.AppImage` runs the client, and `... cli` and
`... server` the other two, each with its own arguments after.

Every run of the workflow also unpacks each package somewhere other than where
it was built, and runs it: the Linux tarball and the AppImage in stock Rocky
Linux 9 and Ubuntu 24.04 containers with no toolchain, and the macOS and Windows packages from a
separate directory on their own runner. A package that does not run fails the
workflow.

## What each operating system will say

Nobody has yet opened a copy downloaded through a browser, so the macOS and
Windows lines below are what is expected of an unsigned program, not what has
been seen.

- **Linux:** nothing. The tarball needs a C library at least as new as Rocky
  Linux 9's and the system's C++ runtime, both of which a desktop install has.
  The AppImage needs the same, and FUSE 3's `fusermount3` to mount itself
  (the `fuse3` package: on Ubuntu's desktop by default; not confirmed for
  Rocky's, where it is `dnf install fuse3`). It asks for no libfuse2. Without
  FUSE it runs extracted: `--appimage-extract-and-run`, or
  `APPIMAGE_EXTRACT_AND_RUN=1`.
- **Windows:** the program is not signed, so a copy downloaded through a browser
  may draw a SmartScreen warning. It needs no Visual C++ redistributable: the
  runtime is linked in, and the workflow checks the program does not ask for it.
- **macOS:** the program is not signed or notarised, so macOS is expected to
  refuse a copy downloaded through a browser until it is allowed in System
  Settings, under Privacy & Security, or its quarantine attribute is removed
  with `xattr -d com.apple.quarantine glideslope_cli`. Signing and notarisation
  are a tail in `COMPLETION_PLAN.md`.
