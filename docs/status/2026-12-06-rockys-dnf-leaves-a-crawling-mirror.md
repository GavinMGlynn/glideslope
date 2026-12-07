# Rocky's dnf leaves a crawling mirror for the next (2026-12-06)

**The item** (Phase 14a, from #517's full run 47609412662): a Rocky 9 test
shard's set-up fetched 20 MB of EPEL's metadata at 10 kB/s, 35 of its 45
minutes, and was cancelled eight minutes into its tests. The set-up retries
a dnf that fails four times, but a mirror that crawls has not failed: dnf's
floor is 1,000 bytes a second, so it waited.

**What changed.** Every Rocky container's first dnf - the git step of
ci.yml's Rocky build, its test shards and its gust-sweep shards, and
package.yml's tarball build and its stock-container smoke, and both stages
of the server's image (deploy/Dockerfile, Rocky 10) - first writes
`minrate=100k` and `timeout=30` to `/etc/dnf/dnf.conf`: a transfer under
100 kB/s for 30 seconds is abandoned and the next mirror tried, and every
later dnf in that container reads the same. If every mirror crawls, dnf
fails, and the set-up's four attempts begin (the smoke's dnf, which had
none, now has them too; the image's build has none, and fails). `.github/actions/rocky-setup`
reads the floor back as dnf reads it and fails unless it is 102400 bytes and
30 seconds, and says how long the set-up took.

**Verification.**

- **Seen red**: the Rocky build's floor written as 50k (cf4c1e1f); its
  set-up refused it in run 47619313741: "dnf reads minrate and timeout as
  '51200 30', not '102400 30'". Reverted.
- The full run (47619804907): all seven Rocky jobs - the build and six
  test shards - said the floor, and set up in 24, 31, 31, 38, 39, 40 and
  43 s; the tarball's build and both stock-container smokes, and the
  server's image, passed.
- Its one failure was not this change's: Windows debug's
  `glideslope_cli_taking_back_every_aircraft_with_flaps_...` found the
  S.23's flaps barely out at the take-back, the situation not built. Its
  own Phase 12c item.
