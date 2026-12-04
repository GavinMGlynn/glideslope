# A hung hand-over test fails with both programs' output

**Worked ahead of phase order** (it is Phase 14b's, tests and tooling): a
hang turns any pull request's run red, as the 14a apt fix did, and says
nothing about why.

**What failed.** CI run 47295869748, job 144918061439 (Ubuntu linux-release
tests 3/5): `a_players_aircraft_taken_back_at_once_is_not_handed_to_the_ai_again_by_its_copilot`
ran into ctest's 900 s with an empty log. Locally it passes 25/25 in about
30 s. The server runs `--seconds 400 --until-empty` and the client 300 s, so
a program did not keep its bound; ctest kills a test and keeps nothing it
printed, so which one was not known.

**What changed.**
1. `tests/cmake/server_hand_over_model.cmake`: the key-printing server has a
   120 s TIMEOUT and the client|server pipeline `HAND_OVER_TIMEOUT_S`
   (now one budget: what is left of 840 s since the script began, not under
   420 s, else "no time left"). On a timeout the test fails with
   "HUNG", both programs' exit states, what the client heard (its `--heard`
   file), the server's output so far and both standard errors.
   (The warm-up already had TIMEOUT 300 and `glideslope_warmed_up` fails it.)
2. **A cause found, a real one though not proved to be this run's.** The
   server's world-runways fetch (`Fleet::runways_`, started on a thread when
   a hand-over planner is set) was a `std::async` future whose destructor
   waits for its thread, and the thread's fetches were not given up as every
   other thread's are (`FetchesGivenUp`; the client's `Ground` does). A
   server that reached `--seconds` while that fetch was retrying a slow or
   trickling source sat through it - about 30 s for five refused tries, much
   longer for a source that sends a byte a minute (the stall timeout is
   per request, 60 s with no bytes, 30 s to connect) - with no output. Now
   a small member declared after the future raises a flag the thread's
   `FetchesGivenUp` heeds, so it fires on every path, a throwing constructor
   too. A way a server could hang, found while placing the CI hang.
   Whether CI's run was this is not known: its log is empty. The runways'
   file is normally in the cache by then (the `downloads` fixture), which
   argues for another cause too; the timeout above is what will say.
3. New test `a_server_told_to_stop_stops_though_the_runways_its_hand_over_is_to_be_told_of_are_still_being_fetched`
   (`server_ends_while_runways_are_fetched.cmake`): the runways' source is
   `http://127.0.0.1:1`, nothing listens, the server is told to stop after
   3 s and must end within 15 s.

**Other places that block on the stepping thread**, read and not changed: the
server's DEM tile fetches on the stepping thread are bounded by 30 s connect
and 60 s stall per request, not in total; `~Copilot` waits for its question,
but giving up is flagged first and a playback answers at once.

**Verification.**
- New test, fixed: passed, ended after 4 s (measured `_took`; 10 s with the first build). With `runways_given_up_ = false` in
  `~Fleet` (the bug): failed (watched), then reverted.
- Hang placed: a temporary `TMP_HANG` in the server (sleep forever after the
  loop, only with `--until-empty`) with `-DHAND_OVER_TIMEOUT_S=25`: see the
  result below; reverted.
- `a_players_aircraft_taken_back_at_once...` and
  `a_server_keeps_stepping_at_its_rate_while_the_runways...` passed.

- Hang placed, result: the temporary server hang with
  `-DHAND_OVER_TIMEOUT_S=25` (the earlier form of the budget; now `HAND_OVER_DEADLINE_S` and `HAND_OVER_MIN_S`) made the script fail after 25 s with "HUNG ...
  (exit states Process terminated due to timeout)", then "what the client
  heard" (its `--heard` file: the client's lines so far), "the server's output
  so far" (its start-up lines, `TMP hanging` as the hang began) and both
  standard errors. Reverted.
- **Found on the way: `execute_process`'s TIMEOUT does not kill the programs
  here.** The documentation says unfinished children are terminated; with
  this machine's CMake the hung server (and in a one-command run, the key
  server) was left running, reparented to init, and one held `flock` on
  `/tmp/glideslope-heavy.lock` for half an hour. Confirmed with
  `execute_process(COMMAND sleep 301 COMMAND sleep 302 TIMEOUT 2)`: the result
  says timeout and both sleeps live on. Web searches turned up the
  documentation only, not a report of this. The script does not kill them
  (a pattern kill is not allowed, and a PID is not to be had from
  execute_process); its message says they may be left, and names the port.
  The same is true of every other script's TIMEOUT: a test that times out
  leaves its programs behind. On CI the job ends; here it is a cost to know.

**Other tests of this shape** (a client|server pipeline or server run with
`--until-empty`; left alone - the shared helpers do not make a timeout
trivial). 85 scripts in `tests/cmake` name `--until-empty`; these 8 have no
TIMEOUT at all: client_online_window, copilots_nearest_station_run,
impair_last_words, server_flags, server_goodbye, server_layout_refused,
server_started_again, server_stranger_full. The other 77 have some TIMEOUT
(often only the warm-up's) and their pipelines should be checked one by one.
Their list is in this PR's description.

**Hash.** `glideslope_cli selftest` untouched: no simulation code changed.

The plan items were cut to the plan's 2-4 lines before the full run; the eight scripts with no TIMEOUT, and the 77 to check, are named here and not there.
