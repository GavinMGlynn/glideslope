# vcpkg's bootstrap is tried again when its download fails

**What was wrong.** A configure that bootstraps vcpkg downloads vcpkg's tool
from GitHub's releases. Three CI jobs in two days failed there, each with the
download refused - `Download failed, server returned HTTP status: 618` on
Windows, `curl: (22) The requested URL returned error: 618` on Linux:

- train #465's Linux x86_64 tarball (run 46509745699), 2026-11-30;
- #467's Windows debug configure, 2026-12-01;
- #464's Windows x64 zip (run 46534081825), 2026-12-01.

Each passed when the job was run again, but each cost a full re-run.

**What changed.** `cmake/RunRetried.cmake` holds `glideslope_run_retried`: a
command run up to N times, pausing a set number of seconds times the
attempt's number between tries, every failure said with its attempt.
`cmake/Vcpkg.cmake` runs `bootstrap-vcpkg` through it, four tries, pausing
15, 30 and 45 s - a minute and a half at most before it gives up, said as
"bootstrapping failed in four tries". Nothing else in the configure changed.

**Verification.** `a_failing_download_step_is_tried_again_up_to_four_times`
(tests/cmake/run_retried.cmake) runs a command that counts its runs in a
file: failing its first two runs, it is run three times and succeeds; passing
at once, it is run once; always failing, it is run four times and its failure
returned. Seen red with the loop cut to one try: "failing twice then passing:
exit 1 after 1 runs, not 0 after 3" and "always failing: exit 1 after 1 runs,
not a failure after 4". From the review: failing once with a second's pause
between tries, it is run twice and has waited at least that second (red with
the pause taken out: "exit 0 after 2 runs and 0 s"); and a command that is one
false-like word (`false`) is still a command, where `if(NOT arg_COMMAND)` had
refused it as missing (red with that check put back). Linux debug configures with the change and runs the
test green. The retry on a real refused download is seen only when GitHub
next refuses one; CI's log says each attempt.

**The same for CI's own downloads.** #468's own draft run then failed Windows
release's build on ccache's zip, from GitHub's releases too, refused with
"618 jwt:expired" - so the refusal is GitHub's signed download link, for any
release asset, not vcpkg's. CI's ccache and nuget.exe downloads are now tried
four times, as windows-setup's Fetch has tried its Vulkan downloads since
2026-10-28, pausing 10, 20 and 30 s. Both steps' PowerShell parsed on the
Windows host; they are run by the train's own full run.

**From the review of the next train:** nuget.exe's comment now says it comes
from dist.nuget.org, not GitHub, so its tries are a precaution; the plan
item's lines are rewrapped.
