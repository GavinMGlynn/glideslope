# A server with no AI aircraft flies its players (2026-12-08)

**The item** (Phase 12c, found writing #518's test): the server built its
fleet only with `--ai` above 0 or a `--fly`, so with `--ai 0` a player was
admitted, given no aircraft, and the server took no step and sent no state
update.

**Decided by the owner, 2026-12-08**: `--ai 0` means no AI aircraft, not no
flying. Tests had pinned the other reading - a server with nothing to fly,
needing no data, and the window client flying alone on it.

**What changed.** The fleet is built whatever `--ai` says, so a server now
needs its data with `--ai 0` too. `--test-nothing-to-fly` is the old server:
no fleet, nobody given an aircraft, no data read. The tests that mint a key
or test sessions alone give it, and the window client's "flying alone" is
tested under it. The deployment's systemd check and CI's container image
check do not: they start the server as an operator would.

**Verification.**

- `a_player_joining_a_server_with_no_ai_aircraft_is_given_hers_and_flown`
  (server_no_ai.cmake, linux-debug): one player on a server with `--ai 0`
  is flown past 90 degrees of bank, and no AI aircraft is run.
- **Seen red**: the old condition put back; "the server flew 0 players'
  aircraft, not one". Reverted.
- The 14 tests whose servers had `--ai 0` for more than minting a key,
  linux-debug: 14 of 14.
- `the_server_refuses_nothing_to_fly_with_ai_aircraft` and
  `..._with_an_aircraft_to_fly`: `--test-nothing-to-fly` is refused, exit 2,
  without `--ai 0` or with a `--fly`. Seen red: run before the refusal was
  built, both failed.

**On the train (#521).** Its plan item came with #518, and is ticked here.
#518's client_join_levers_late.cmake, written beside this, mints its key
with `--test-nothing-to-fly` too.

**From the review of #521.**

- CI's container image check gives the server no `--data`, and the fleet
  looked for it in the directory the server was run in, where the usage says
  `data/` beside the program: the server would have exited, on a full run
  alone. The fleet now has the same default. server_no_ai.cmake's server is
  run with no `--data`, from a directory with none.
- A `--metar` with no `--station` was put at 0, 0 with no aircraft to say
  where. It is where the plan starts, said as the server starts, and the
  same test holds it.
- deploy_systemd.cmake gave the server four seconds to listen, which now
  builds its fleet first. It waits for the server's word, or its end.
- `--test-nothing-to-fly` with AI aircraft or a `--fly` is refused, above.
- **Seen red**, each reverted: the METAR put at 0, 0 ("the METAR's station
  is not where the plan starts"); and the fleet's data with no default, the
  server gone before it was flying and the client waiting on it past a 60 s
  limit.
- **Found by the data's default**: server_flags.cmake tried each flag as
  `FLAG --dry-run`, and one that takes a value took `--dry-run` as it. The
  server then ran for real, left a store named `--dry-run`, and ended only
  for want of its data; with its data found it ran for ever. Each is now
  tried with `--dry-run` first, and one that does not end in a minute fails.
