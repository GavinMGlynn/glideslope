# The Linux download without its debugging information (2027-01-02)

The release workflow's first run, without a tag, passed (run 53161244964): four
packages and their sums, no release made. It showed the Linux downloads at
220 MB (the tarball) and 195 MB (the AppImage), where macOS's is 33 and
Windows' 38: the Linux programs carried their debugging information.

Now the packaged programs are without it, and keep their functions' names, so
that a crash's stack still reads. The build tree's copies are as they were.

Built here, the tarball is 38 MB and the AppImage 35 MB.

## Verification

`tools/check_linux_package.sh`, which every pull request's package job runs on
the tarball and the AppImage, fails a program that carries debugging
information. It failed on the trial run's own tarball ("glideslope carries
debugging information") and passes on one made with this change. It also
asks that all three programs are there: a tarball made without the server is
refused, where before nothing looked for it.
