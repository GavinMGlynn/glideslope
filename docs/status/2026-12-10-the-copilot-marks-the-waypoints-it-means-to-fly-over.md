# 2026-12-10: the copilot marks the waypoints it means to fly over

**What now works.** Both models are told that a waypoint is flown by unless
it is marked `flyover`. Flown by, the turn to the next waypoint begins short
of it and cuts the corner; marked, the waypoint is flown over and turned from
after. Asked to fly over the Sydney Opera House and turn there for Manly,
Claude Haiku 4.5's copilot marked it, and the Cessna passed **1 m** from the
Opera House. A player's copilot's route carries the mark to the server:
**the protocol moves to 34 (`22`)**, because a `COPILOT_ROUTE` waypoint's
kind may now be `02`, flown over.

## The verification

- **Recorded and played back.**
  `the_copilot_told_to_fly_over_a_landmark_and_turn_there_marks_it_and_it_is_flown_over_by_anthropic_as_recorded`
  (tests/cmake/cli_copilot_flown.cmake, scenario `flyover`). A C172P off
  Bondi at 1,500 ft is told "fly over the Sydney Opera House, turn there and
  fly to Manly, then orbit over Manly beach". It is recorded in
  tests/data/copilot/flyover-anthropic.jsonl, which was checked to hold no key.
  - The copilot's first route: `OPERA_HOUSE (flown over) MANLY MANLY`.
  - She passed OPERA_HOUSE 4 m off and came within 1 m of the Opera House
    itself (33.8568 S, 151.2153 E). The test holds both to 100 m.
- **On the server.** `a_copilots_route_waypoint_marked_flyover_is_flown_over_by_the_server_within_100_m`
  and `a_copilots_route_waypoint_not_marked_is_flown_by_on_the_server_its_corner_cut`
  (tests/cmake/server_route_flyover.cmake) give an AI C172P a route as a
  copilot's would be given (`--ai-route`): Bondi to the Opera House, then to
  Manly. Marked, she passed the Opera House **4 m** off, flown over.
  Unmarked, she flew it by **1,064 m** off. The server now says each waypoint
  of a copilot's route passed, how near, and whether flown over or by.
- **Unit tests:**
  - Both models are told `[flyover]` and what it does.
  - An answer marking one waypoint is read with that one flown over and the
    other two not (3 of 3 kinds checked). It is sent and read back so, and
    the route being flown is told back to the copilot with the mark. A route
    with none marked is told back as before.
  - On the wire, a route flown by, over and round reads back as written. The
    flown-over waypoint is written of kind `02`, at the same size as one flown
    by. A kind of `03` is refused (19 refusals in all, counted).

**Seen red:**

- With the navigator made to ignore `flyover`, the played-back flight passed
  OPERA_HOUSE **1,996 m** off and the test failed.
- With the one conversion from a plan to a `COPILOT_ROUTE` dropping the mark,
  the copilot unit test failed at OPERA_HOUSE.
- With the server's plan text from a `COPILOT_ROUTE` dropping the mark, the
  marked server test failed: flown by, 1,064 m off.

## What was built

- **What the models are told.** Both models' instructions now give
  `waypoint ... [flyover]`, and say what a waypoint flown by does to a turn
  and when to mark one: a place the pilot asked to fly over, or to turn at.
- **One conversion from a plan to a route.** Three places built a
  `COPILOT_ROUTE` from a plan by hand: a player's copilot, the server's
  hand-over copilot and a route file. All three now use
  `frontend::route_of`, so the mark cannot be dropped by one of them alone.
- **On the wire.** A waypoint's flag byte becomes its kind: `00` flown by,
  `01` an orbit, `02` flown over. Sizes do not move; docs/TRANSPORT.md says so.
- **`glideslope_cli fly-copilot --over LAT LON`** says the nearest the aircraft
  came to a landmark, and each answer's route marks the waypoints flown over.

## Every recording made again

Telling the models the word changes the instructions every request carries,
so every recording was made again. That covers the copilot's and the
planner's, for the CLI and the server: 16 recordings, asked live of Claude
Haiku 4.5 (11), Sonnet 5.5 (1), GPT-5.5 (3) and GPT-5.4 mini (1), each the
model it was recorded with before, by the `live` tests with
`GLIDESLOPE_LIVE_MODEL=1`. Fifteen passed live; take-back's skipped, for
the reason below. All were then played back. All 59
tests that play back a recording, or ask a copilot or a planner, pass. Keys
were read from `~/.config/glideslope` at run time. No recording holds one:
`x-api-key`, `Bearer`, `sk-` and the first 24 characters of each key were
searched for, and none was found.

- **One answer is written in by hand, as before**: `take_back-server-anthropic.jsonl`'s
  second. Haiku answered `keep` in all three live runs, which tests nothing,
  so that answer is the route the old recording had, with its "note" line
  (tests/cmake/server_copilot.cmake says why).
- **One plan was asked three times.** On the first asking, Sonnet 5.5's plan for
  the F-35B (`takeoff 500`, then a waypoint at 2,000 ft and 250 kt, then
  `land_vertically`) was taken by the planner, and she was wrecked soon after
  her climb-out. Nothing in this change touches how she flies: the
  simulation's code is not changed here. It is a new Phase 13 item, with the
  plan. Asked twice more, both of Sonnet's plans landed her, and the last is
  kept: to CENTENNIAL_PARK (33.8985 S, 151.2330 E), landed 0.0 m from it at
  3.0 ft/s.

## Limits

- The instruction's sentence could be read as saying a marked waypoint cuts
  the corner, as its dash clause follows `flyover`. Haiku read it rightly.
  Rewording it means recording everything again, so it waits for the next
  change that does.
- `flyover` has been asked of one model at one landmark. A
  model's sense of where a landmark is, is its own: Haiku put the Opera House
  within a few metres.
- The selftest hash does not move: linux-debug `5b8493497b1073e2`, as on
  main. Nothing under `src/sim/` is changed.
