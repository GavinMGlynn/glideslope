# The window client with `--after-ready` waits for its handshake

**What was wrong.** Nightly run 46900189473 (job 143527324361, linux-debug
under ASan, the multi-process tests five times each, four at once): on its
third run, `the_client_with_the_window_asking_a_server_for_her_vertical_landing_loading_is_told_it_and_flies_her_at_its_weight`
failed after 225 s with "the client drew nothing: glideslope: cannot reach
127.0.0.1:24973". Runs 1 and 2 had passed in 487 s and 469 s.

**Why.** The client waits for the server's `--ready-file` (up to five
minutes), and then tried the handshake for its default `--connect-wait` of
five seconds. The server answers a handshake only after it has built the
aeroplane asked for (`fleet->give`, in the initiation's handling): an F-35B,
in a debug ASan server sharing a runner with three other window tests. The
server's own words are lost (below), so the slow step is inferred, not seen:
the ready file existed, so the server was up, and it answered nothing for
five seconds. The client gave up with the server alive. Not a port clash (each test's port is its own, and the
port lock holds it machine-wide; nothing said "cannot listen"), not the
server's `--seconds 300` bound (the whole test ended at 225 s, and the bound
counts from the ready file), and not PR #490's pattern of a server stopping while
its client waited for terrain: here it was the client that stopped first.

Five tests had met it already and were given `--connect-wait 120` one by one
(`client_swaps_flaps_moving.cmake`, `client_take_over_stick.cmake`,
`client_every_lesson.cmake`, `client_lesson_screen.cmake` and
`client_lesson_put_back_fails.cmake`, the last two dropped on its train); about two dozen scripts run the window
client with `--after-ready`. (`glideslope_cli connect` has an `--after-ready`
of its own, with a 60 s handshake, and is untouched.) The fix is the
client's, once, for all of them, and the five drop their `--connect-wait
120`: **with `--after-ready` and no `--connect-wait`, the handshake is tried
for 300 s**, the bound the ready file is waited for. A server that has
written its ready file is there; an answer later than five seconds is a slow
machine, and nothing gives up sooner than a slow machine needs. Without
`--after-ready` - a person's client - the default is five seconds still.

**What the log could not show.** The server's standard output does not
reach the test: in `execute_process` with two COMMANDs the first's stdout is
piped to the second's stdin. The server's stderr was empty. Once the client
had gone, the server, having admitted it, let it go at its `--timeout 30`
and stopped `--until-empty` (or was ended writing to the closed pipe); either
way its end follows the client's.

**The libvulkan leak** is not a cause. LeakSanitizer reports two 128-byte
allocations inside `vkEnumeratePhysicalDevices` (Mesa's driver, made in
`SDL_CreateGPUDevice`) on every run of the window client; the test judges
them as libraries' own ("4 leak reports were allocated by libraries loaded at
run time; not glideslope's") and passes. It appeared in the failure only
because the failure message prints everything the client wrote to stderr.

**The test now builds the situation.** The SERVER case runs its server with
`--test-stopped-once 0 8000`: at the first pass after its ready file, before
reading any datagram, the server stops 8 s - so the handshake is answered
late on every run, not only on a loaded runner.

**Verification** (linux-debug, ASan, WSL): with the fix, the SERVER case
passes (191 s). Seen red: with the client's default put back to five seconds
whatever `--after-ready` says, it fails after 63 s with "glideslope: cannot
reach 127.0.0.1:24973", the nightly's message; the deliberate bug was then
reverted. Still to see: every run of a dispatched nightly passes, since
the slow step on CI was inferred, not seen.

**Seen on the nightly (2026-12-04).** Nightly 47175116817, the first with
this fix on main (d403ff5e), ran the test five times in Linux debug and
passed all five; the item is ticked on it.
