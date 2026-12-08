# Ubuntu jobs leave every cloud's mirror, not only Azure's (2026-12-09)

**What failed.** #525's full run 48089874140: five Ubuntu test shards, none
of them by a test. Three gave up in `ubuntu-setup` ("apt would not complete
in three attempts": linux-release 4/5, linux-debug 9/15 and 15/15) and two
spent 41 minutes there and were cancelled at their hour (linux-release 2/5,
linux-debug 4/15). The runners' mirror list named Amazon's mirrors,
`us-west-2.ec2.archive.ubuntu.com` and `us-east-1.ec2.archive.ubuntu.com`.
The two that finished fetching did so at 22 and 33 kB/s. The run's other 17
Ubuntu jobs, on `archive.ubuntu.com`, had their 54.1 MB in 9 to 63 s.
The fix of 2026-12-04 moved apt off Azure's mirror by its name, so it
neither moved these nor failed on them.

**What changed.** `.github/actions/ubuntu-setup/action.yml` rewrites any
`*.archive.ubuntu.com` - Azure's, Amazon's, a country's - to
`archive.ubuntu.com` in the same three places, says which mirror each file
named, and fails the step if any is left.

**Verification.** The step's own lines, taken from the action and run over
made sources: a mirror list naming us-west-2.ec2, a deb822 file naming
Azure's and us-east-1.ec2, and a `sources.list` naming `au.`.

- **Seen red** with the lines as they were: the step passed, with both
  Amazon mirrors and `au.` still named.
- With them as they are: only `archive.ubuntu.com` is left, and
  `security.ubuntu.com`, which is not a mirror of it, is untouched.
- With the rewrite (`sed`) taken out, the step fails: "apt still names a
  mirror", and each file and line that does.

**Not claimed**: that a mirror of another name (`mirrors.kernel.org`) is
moved or found - the check looks for `*.archive.ubuntu.com` only; or that `archive.ubuntu.com` is never slow. apt still has no
floor on its rate, as dnf has; if it crawls, the job runs out as these did.
