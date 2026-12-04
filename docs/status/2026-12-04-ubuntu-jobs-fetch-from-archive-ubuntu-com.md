# Ubuntu jobs fetch their packages from archive.ubuntu.com

**What failed.** On 2026-12-04 five Ubuntu test shards were cancelled at
their 60 minutes with no test failed: #496's linux-release 1/5 (job
144703034223), #499's linux-debug 10/15 (144762977728) and #498's
linux-debug 1, 4 and 12 of 15 (144807791194, 144807791232, 144807791180).
Each spent 22 to 36 minutes in `ubuntu-setup`, apt saying "Fetched 49.2 MB
in 26min 39s (30.8 kB/s)" from `azure.archive.ubuntu.com`, the mirror the
runner image points apt at. The step's watch stops an attempt only after
120 s without progress, and this mirror trickles rather than stalls, so it
never fired. The runner-images project reports the same since October 2026
(actions/runner-images#15142, #14823, #12949) and points at the mirror, not
the image; the workaround others use is another mirror.

**What changed.** `.github/actions/ubuntu-setup/action.yml` rewrites
`azure.archive.ubuntu.com` to `archive.ubuntu.com` (http or https) in
whichever of `/etc/apt/sources.list`, `/etc/apt/sources.list.d/` and the
mirror list `/etc/apt/apt-mirrors.txt` names it, says each file it moved,
and fails the step if Azure is still named anywhere there - so a future
image that names it somewhere new is found by a red step, not by a slow day.
Rocky jobs run in containers with their own mirrors and are untouched.

**Verification.** The rewrite and its check, run against a copy of the
three places (a deb822 `ubuntu.sources`, a mirror list, a `sources.list`):
both Azure entries moved and the check passed; a `sources.list` naming
Azure over https, before the rewrite took https too, failed the check
("apt still names azure.archive.ubuntu.com"); with https covered, it moved
and passed. On CI, full run 47271311945: every one of its 22 Ubuntu jobs
that sets up passed the step - which fails if Azure is still named - and
set up in 30 to 61 s, against 22 to 36 minutes that morning; linux-release
1/5's log says "apt's mirror moved off Azure in /etc/apt/apt-mirrors.txt"
(the image names Azure in its mirror list) and "Fetched 54.1 MB in 17s
(3100 kB/s)".
