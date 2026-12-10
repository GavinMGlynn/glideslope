# 2026-12-11: a copilot answers with a landing, and the server flies it

**What now works.** A player's Cessna starts 8 nm out on Sydney's runway 25
extended centreline. Its copilot, Claude Haiku 4.5, is told "join a six-mile
final for runway 25 at Sydney airport and land". It answered with a route
ending in `land` on YSSY 25, and the server flew it. She touched down at
**164 ft/min, 2.11 m right of the centreline, and stopped 605 m along**,
nothing wrecked. Both models are now told where the final approach begins:
6 nm out on the runway's extended centreline, straight in.

## The verification

`a_players_copilot_asked_to_land_at_an_airport_nearby_answers_with_a_landing_the_server_flies_as_recorded`
plays back tests/data/copilot/land-server-anthropic.jsonl. It runs
tests/cmake/server_copilot.cmake with `LAND=ON`:

- The client asks its copilot on the player's machine and sends the route as
  a `COPILOT_ROUTE`.
- The server must fly it until she touches down on a runway and stops there.
  It must say both, and no wreck.
- No waypoint may be said passed at a distance never measured (below).
- The session runs about 1,075 s on the session's clock, in real time, so the
  test takes about 18 minutes. Its time limit is 1,800 s.
  - She stopped on the runway **969 s** in, by the server's clock.
  - The client stays until 1,075 s, about 105 s later.

The recording was asked live, with `GLIDESLOPE_LIVE_MODEL=1`. Haiku's
answers:

1. `land YSSY -33.937500 151.190002 20 254 2530`, the landing alone. The
   client refused it: "the plan has no waypoints". This is a new Phase 13
   item.
2. `waypoint FINAL -33.9269 151.2371 1500 60` then the same `land`. Flown.

**Seen red:**

- **Before the models were told where the final begins**, Haiku put its last
  waypoint over the airport or 1.2 km from the threshold. This happened in
  each of four askings:
  - "land at Sydney airport", from off Bondi;
  - "land on runway 25 at Sydney airport", from off Bondi;
  - the same, from 8 nm out;
  - "join a six-mile final ...", from 8 nm out.

  The server then flew her back out to the 6 nm gate. She was still short of
  her landing at 420, 615, 495 and 615 s, and the test failed each time.
- **Told where it begins**, Haiku put FINAL 4.4 km out. At 900 s she had
  touched down but not yet stopped, and the test failed.
- **The server said "passed FINAL_4NM inf m off"** in the first runs. Her
  approach is flown by a navigator of its own, which counts its waypoints
  from 0. The leg kept from the route before named one of them, though no
  distance to it had been measured. The new check was run against the
  saved output of the three runs made before the fix: it failed on each, and
  passed on all four runs after it. The server now starts counting afresh
  whenever the controller makes a new navigator. It is told so by a count
  the controller keeps (`Controller::navigator_generation`). A navigator is
  made in place, so its address never changes, and its count back alone
  would miss one that begins part-way.

## What was changed

- **Both models' instructions** (src/copilot/copilot.cpp, planner.cpp):
  - After the last waypoint, the autopilot flies to the final approach,
    "from a point 6 nm (11 km) out on the runway's extended centreline,
    straight in along it". So the route should end short of that point, on
    the side the aircraft is coming from, and not over the airport.
  - The `flyover` sentence is reworded so that its dash clause no longer
    follows `flyover`: "A waypoint is flown to and passed. Unmarked, it is
    flown by: ...". 2026-12-10's status file named it a limit, to be fixed by
    the next change that records everything again.
- **The server:**
  - The learnt landing's touchdown line now ends with the time she stopped,
    "N s in".
  - The progress line's "N of M" counts the waypoints the navigator is
    flying, not the copilot's route: it read "2 of 1" on the approach.
  - The learnt landing's touchdown line names the runway from the landing
    itself. A player's aircraft has no announced runway, and the name would
    have been blank.

## Every recording made again

The instructions every request carries changed, so every recording was made
again by the `live` tests, as on 2026-12-10, each with the model it was made
with before: 17 recordings, plus the new one. Keys were read from
`~/.config/glideslope` at run time. No recording holds one: `x-api-key`,
`Bearer`, `sk-` and the first 24 characters of each key were searched for,
and none was found.

Some answers were written in by hand, each saying so in a "note" line:

- **take_back-server-anthropic.jsonl's second answer**: Haiku answered
  `keep`, as before.
- **Two new recordings for the test of two aircraft wrecked together on one
  runway**: 16r-cbd-orbit-openai.jsonl and 16r-cbd-orbit-anthropic.jsonl.
  - The test needs both aircraft standing on 16R at once.
  - Asked again, GPT-5.4 mini chose 34L and Haiku chose 07.
  - So each file holds that model's 2026-12-10 answer from 16R, in the
    request as asked now.
- **centennial-park-fast-climbout-anthropic.jsonl** (from #531) is made again
  as before: the new Centennial Park recording, with Sonnet's answer that
  climbs out at 250 kt written in.

All 74 tests that play back a recording, or ask a copilot or a planner, pass.

## Limits

- **A route of `land` alone is refused**, though on final it is the right
  answer: a new Phase 13 item.
- **A player's aircraft handed to her landing at its gate is not announced**,
  as an AI's is, so the test checks for her touchdown and stop instead.
- **The landing was asked of one model, once, at one runway.** The pilot named
  the six-mile final: asked only to land, Haiku's route took her the long way
  round.
- The selftest hash does not move: nothing under `src/sim/` changed.
