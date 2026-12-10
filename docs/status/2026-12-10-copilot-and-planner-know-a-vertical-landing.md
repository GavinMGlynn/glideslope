# 2026-12-10: the copilot and planner know a vertical landing

**What now works.** Asked to land the F-35B vertically at a named place, the
planner's model answers with a plan that ends in `land_vertically` at a loading
she can hover at. The server flies that plan, and she is landed on the point.
A copilot's route may end in a vertical landing too, and the server flies it.
**The protocol moves to 33 (`21`)**, because `COPILOT_ROUTE` now carries a
vertical landing; servers and clients are updated together.

**What is still missing.** No recording of the *copilot* (rather than the
planner) answering with a vertical landing has been made. The copilot's half
is proved by unit tests and by a route given to the server as a copilot's
would be (`--ai-route`). Phase 13's item "No model has yet been seen to answer
a copilot's question with a landing" stays open.

## The verification

- **Recorded and played back.** `an_f35b_planned_from_the_ground_to_land_vertically_on_a_named_place_is_landed_there_as_recorded`:
  the task (assets/tasks/sydney-to-centennial-park-vertically.task) asked
  Claude Sonnet 5.5, recorded in
  tests/data/copilot/centennial-park-vertically-anthropic.jsonl. Its plan:

  ```
  aircraft f35b
  loading vertical_landing
  runway 07 -33.943699 151.164001 16 74 2530
  takeoff 500
  waypoint BOTANY_NORTH -33.9150 151.2050 2000 220
  land_vertically CENTENNIAL_PARK -33.8980 151.2330 10
  ```

  The point is about 70 m from the park's centre (33.8985 S, 151.2335 E); the
  test allows 500 m. The server flew her at 37,530 lb. She took off from 07,
  hovered over the point and landed **0.0 m from it at 3.0 ft/s**, 58.1 s
  after her hover over it began (10 s asked).
- **A copilot's route, on the server.** With a route of one waypoint over Bondi
  and then `land_vertically` on Centennial Park, the F-35B at her
  vertical-landing loading lands 0.0 m from the point at 3.0 ft/s, 78 s after
  her hover over it began (30 s asked). At her model's own 45,400 lb the same
  route is refused: "she weighs 45400 lb, more than the 39837 lb she hovers at".
- **Unit tests**, each with its space counted:
  - every one of the 16 aircraft has a hover weight exactly where her model has
    a lift system, and the F-35B's is her model's own figure;
  - only the F-35B is told of a vertical landing, by both the planner and the
    copilot (16 of 16 walked). Her copilot is told she may, she may not, or
    her weight is not known;
  - 8 ways a plan's vertical landing is refused and 11 ways a route's is, each
    told back;
  - the route message reads back, each of its 3 new numbers refuses NaN and
    both infinities (9 tried), 4 new malformed routes are refused (19 in all),
    and its size at its limits is 1,012 bytes, or 996 with a vertical landing.

**Seen red:**

- With the weight check taken out, the copilot refusal test and the server's
  too-heavy test failed.
- With the server not loading a planned aircraft at her plan's loading, she
  never hovered and the played-back test failed.
- The over-the-point fix below was seen red on the first live run.

## What was built

**What the models are told.** Only an aircraft with a lift system is told
anything new, so that what every other aircraft is asked, and the 13 existing
recordings, are unchanged.

- The planner is told her hover weight (the model's `fcs/stovl-hover-most-lbs`,
  39,837 lb) and the loadings at or under it, `vertical_landing` (37,530 lb) and
  `combat` (39,750 lb). It is told that a plan landing vertically names one as
  its second line, and how `land_vertically` is written.
- The copilot is told what she weighs and whether she can land vertically now.
  An answer that is no route is told `land_vertically` among the lines it may
  be only by her; every other aircraft is told back as before.

**The checks** (`copilot::vertical_landing_refusal`), shared by the copilot and
the planner. A vertical landing is refused:

- in an aircraft with no lift system;
- with her weight unknown, or over her hover weight;
- after an orbit flown for ever;
- on a point more than 200 km away;
- in a glide (the copilot's).

The planner also refuses a loading it was not told of, and a vertical landing
with no loading named.

**The hover weight** is read from the model's file as data (`sim::hover_most_lbs`),
not by loading JSBSim. A test holds it to the loaded model's property.

**On the server:**

- A model's plan is flown at the loading it names. Before, `add_planned`
  ignored a model plan's `loading` line, so a planned F-35B flew at 45,400 lb
  and could not hover.
- A route's vertical landing is checked against what she weighs as the server
  has her, and flown.
- The server says when she hovers over the point and when she lands on it.

**In the clients.** Both clients pass her predicted weight to the player's
copilot. While the AI flies her, that is what she weighed when it took her:
more than she weighs, so the check errs heavy.

## Found on the way, and fixed: the hover was counted from where she stopped

The first live run hovered 1.3 km short of the point. She was moved over it in
the hover and let down **75.7 m** from it. Her conversion had begun as she
passed the last waypoint, still turning towards the point, and stopped her short.
The Controller counted the plan's hover seconds from the moment she reached the
hovering stage, wherever she was, so she let down before she was over the point.

Now the plan's hover is counted only once she hovers within 10 ft of the point
(`Controller::over_point_since_s`). The count resets if she drifts more than
20 ft away before her let-down begins, and once begun the let-down is latched.
The existing unit flight (a plan converting straight towards its pad) still
touches 0.0 ft from it, 110 s after she first reached the hover.

## Limits

- The hover over the point has been flown only in still air. Its count restarts
  if she drifts more than 20 ft from the point before her let-down begins, so
  air that never held her within that for the plan's seconds would keep her
  hovering. No flight in wind has tried it.

- The point's ground is not checked. A model may put her down on water or on a
  slope, as a player's own STOVL landing may (THREATS.md).
- A model's sense of where a place is, is its own. Claude Haiku 4.5 put
  Centennial Park about 2 km off, and Sonnet 5.5 within about 70 m. The
  recording is Sonnet 5.5's, and the test holds the point to 500 m of the place.
- The selftest hash does not move: linux-debug `5b8493497b1073e2`, as on main.
  It flies the C172P, and nothing here touches her.
