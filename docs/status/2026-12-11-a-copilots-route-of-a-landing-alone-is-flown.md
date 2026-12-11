# 2026-12-11: a copilot's route of a landing alone is flown

**What now works.** A copilot's route may be the landing alone, with no
waypoint before it. A player's Cessna starts 8 nm out on Sydney's runway 25
extended centreline, and her copilot, Claude Haiku 4.5, is asked to join a
six-mile final and land. Its first answer was
`land YSSY -33.937500 151.190002 20 254 2530`, nothing else. Until now the
client refused it ("the plan has no waypoints") and asked again. Now the
server flies it straight in: the legs to the 6 nm and 4 nm points on the
centreline, then her landing. She touched down at **165 ft/min, 2.09 m right
of the centreline, and stopped 605 m along, 501 s in**. With the waypoint
Haiku's second answer put first, she stopped 969 s in.

## The verification

`a_players_copilot_asked_to_land_at_an_airport_nearby_answers_with_a_landing_the_server_flies_as_recorded`
plays back tests/data/copilot/land-server-anthropic.jsonl, now only its
first exchange. That answer is Haiku's as recorded on 2026-12-11, not edited.
The second exchange would never be asked now.

When played back, the test now also requires the server to say
`aircraft N flies its copilot's route of 0:, landing on ...`. Asked live, a
model may still put a waypoint first, and that route is flown too, so the
live variant does not require it.

**Seen red:**

- The new check was run against the server output of the last run before the
  change, which flew `FINAL` then the landing: it failed.
- The first run after the change failed on the existing check that the
  server reports the route's progress at least twice. The server read an
  empty list of waypoint names as "no route", and said nothing of it. It now
  keeps a flag beside the list (`copilot_route_lands_alone`), and the
  progress lines name the legs to final: `to FINAL_6NM, 1 of 2, 3198 m`.

Unit tests:

- **The plan reader**: a landing alone with a `start` in the air is read,
  with no waypoint. A `start` alone, and a vertical landing alone after a
  `start`, are still refused for having no waypoints. Read as a plan file,
  the landing alone is refused too.
- **The navigator**, given a landing alone, is finished from the start and
  sets no height or speed. Seen red: without its guard, the test failed when
  the navigator took the last of no waypoints.
- **The wire**: a `COPILOT_ROUTE` of a landing alone reads. One of no
  waypoints and no landing, or a vertical landing alone, is refused (20
  refusals, all tried).

## What was changed

- **sim::parse_flight_plan** takes a plan of no waypoints when it starts in
  the air and lands. A plan without a start begins at its first waypoint, so
  it still needs one.
- **A plan file still needs a waypoint**: the server's `--plan`, the
  client's and `glideslope_cli fly-plan` read with `sim::parse_plan_file`,
  which refuses one with none. Before that, fly-plan said a landing alone was
  "flown, 0 s in"; and the server takes a plan of no waypoints to mean none,
  so a player's aircraft left behind would have been removed, not handed to
  the AI.
- **COPILOT_ROUTE** may carry no waypoints when it carries a landing:
  **protocol 35 (`23`)**, since a server of `22` would refuse it. The seven
  places changed together; docs/TRANSPORT.md says it in the version list and
  the route's table.
- **The server** measures the route's line from the runway's threshold when
  there is no first waypoint; so does the client's.
- **The navigator** holds no waypoint's height and speed when its plan has
  none. The controller replaces it with the approach's legs before it
  steers it.

## A recording written in by hand

`engine-anthropic.jsonl`, the Cessna gliding to a runway after her engine
stops, failed its playback on CI. Haiku's sixth answer there, with the
engine stopped, is `land YSSY ...` alone. It was refused for having no
waypoints. Now it is read, and refused instead for having no `glide`: "the
engine has stopped: the route must begin with `glide AIRSPEED_KT`". So the
seventh request, which carries the refusal, no longer matched the recording.

In exchanges 7 and 8 the refusal is now written in by hand, each with a
"note". Haiku's answers are as recorded. The flight played back comes down
to 300 ft 552 m from YSSY 25's threshold, 371 s after the engine stopped.

## The nightly's repeat job: 150 minutes a shard

Measured at last, the landing's test (1,087 s on Linux debug; it was priced
at the 60 s every unmeasured test is) runs five times one after another in
the nightly's repeat job: 5,435 s, and half as long again is 136 minutes,
past the job's 120. The shard check failed this pull request's full run on
it (Rocky 9 release 2/6, Ubuntu debug 3/15), and does so again on this
branch with the job at 120; at 150 (`timeout-minutes` and the dealing's
`-DMINUTES`) it passes. Each shard still holds about 77 minutes of work.

## Limits

- **The models are not told** a landing alone is a route: the instructions
  are unchanged, so no recording had to be made again. Haiku answered it
  unprompted.
- **A vertical landing alone** is still refused. An F-35B's route ending in
  `land_vertically` needs a waypoint before it.
- **"has flown its copilot's route of 0"** is what the server would say of a
  landing alone whose legs to final were flown. In this test her approach
  takes over first, and the line is not said.
- The selftest hash does not move.
