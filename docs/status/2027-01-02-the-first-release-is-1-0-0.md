# The first release is 1.0.0 (2027-01-02)

**Nothing is released yet.** The owner chose 1.0.0 for the first release, where
0.1.0 had been prepared. The project's version, and so every program's
`--version` and every package's name, is 1.0.0, and the release notes are
`docs/releases/1.0.0.md`. They name one more limit: a turns lesson flown well
is now and then debriefed to hold the bank steadier (an open item of the plan).

What does not work yet is as it was, and the notes list it.

## Verification

Built here on Linux: `glideslope-1.0.0-linux-x86_64.tar.gz` and the AppImage
made from it each pass `tools/check_linux_package.sh`, which asks that the
program's `--version` is the one in the file's name. macOS's and Windows'
packages are checked by the pull request's `package` workflow.

Next: the tag `v1.0.0` on `main`, from which the release workflow makes a
draft (`docs/RELEASES.md`).
