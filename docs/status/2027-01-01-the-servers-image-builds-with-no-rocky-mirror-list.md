# The server's image builds with no Rocky mirror list (2027-01-01)

CI's "The server's container image" failed on #608 (run 53126351919) before it
had built anything: `Failed to download metadata for repo 'baseos': Cannot
prepare internal mirrorlist: No URLs in mirrorlist`. Rocky's mirror service
was answering every Rocky 10 repository `# FAILED TO CONSTRUCT FALLBACK`, with
no mirror in it, for over an hour; Rocky 9's list answered as ever. Trying
again could not help.

Now each stage of `deploy/Dockerfile` asks for the base repository's index
first, and where that fails turns its Rocky repositories from the mirror list
to Rocky's own host, `https://dl.rockylinux.org`, the address each repository
file carries commented out. The packages' signatures are checked either way.
EPEL's repository, which has a list of its own, is untouched.

**Verified** on the development machine, Rocky Linux 10, while the list was
still empty: dnf given copies of its repository files failed as CI's did; the
same two substitutions made, it read BaseOS, AppStream and CRB and found
`gcc-c++`, `ninja-build` and `shadow-utils`.

**Not shown**: the image itself was not built here, Docker not running; CI's
job builds it. CI's other Rocky jobs are on Rocky 9 and have no such fallback.
