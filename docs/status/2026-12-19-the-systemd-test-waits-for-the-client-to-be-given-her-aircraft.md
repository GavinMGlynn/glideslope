### The systemd test waits for the client to be given her aircraft, 2026-12-19

Phase 12a tail: `a_server_started_by_systemd_accepts_a_client` waited a fixed
three wall-clock seconds. Closed: it waits on the event.

**What failed.** CI run 50463965398, job 155710786085 (Ubuntu linux-release,
tests 1/5, three tests at a time): `glideslope_cli connect ... 3` said "stayed
3.0 s, answered 0 pings and heard 0 state updates". `connect` returns 1 unless
it answered at least one of the server's knocks (`return answered > 0 ? 0 : 1`
at the end of `stay`), so a server that said nothing in three wall-clock
seconds - the first one in 40 failed runs - failed it. Nothing was wrong with
the server; the stay was too short for a starved machine. CLAUDE.md: nothing
gives up on a slow machine sooner than a slow machine needs.

**The change** (tests/cmake/deploy_systemd.cmake alone; the option existed):
the client runs `connect ... 280 --until-held 0.5`, which leaves once its own
aircraft has been given and heard for half a second of the session's clock;
280 s is only the most. The test also fails unless the client says her
aircraft was heard (stderr's "my aircraft heard from F s to T s") for at least
0.5 s: at the ceiling the client exits 0 on pings alone, and any one update
would not prove she was given and held.

**Verification, seen** (systemd --user works here; the built server and cli
were the main working copy's linux-release; the change is the script's alone,
so no rebuild). The server is stopped (SIGSTOP through systemctl) for six
seconds as it logs admitting the client:
- the old three-second stay with the new assertion: "stayed 3.0 s, answered 1
  ping and heard 0 state updates", exit 1 (red);
- the new stay: waits through the stop, hears updates, passes;
- the new test unfrozen: passes.
Not reproduced: the CI failure's exact "answered 0 pings" - a stopped server
still answers the initiation's first knock - so the old test alone stays
green under the stop; the 0-pings case is the same starvation a little
earlier. `--test-step-ms`, `--test-slow-start`, `--test-pace` and 48 busy
loops did not starve the stay. The ctest itself, and a clang build, were not
run: no build in this worktree, and the heavy lock was held by another job.
