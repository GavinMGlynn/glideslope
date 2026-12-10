# 2026-12-11: an F-35B past her point is moved back to it at her hover speed

**What now works.** Sonnet 5.5's plan for the F-35B at Sydney flew her into
the ground every time; the server now lands her on its point. The plan is:
take off from 07, climb out to a waypoint at 2,000 ft and 250 kt, then
`land_vertically` on Centennial Park, 3.3 km past that waypoint. The
planner takes it as given; nothing is refused.

## What was wrong

- From 250 kt she cannot stop in 3.3 km. Her vertical landing was due as
  soon as she passed the waypoint. She slowed wing-borne to her 200 kt
  conversion speed, converted over the point, and came to a hover
  **3.2 km past it**.
- Becoming hovering, she was told to hold over the point at once. Her
  translational-rate move to a point measured how far she had to go from
  that hold, which was already the point, so it never ran. The hover law's
  own place loop pulled her the 3.2 km instead, with nothing holding its
  speed. She went tail first, gathering speed to 115 KCAS at 50-150 ft over
  the ground, until her nose dropped to -15 degrees and she hit the ground
  sinking at 1,511 ft/min.

## What was changed (src/sim/transition.cpp)

- **She comes to a hover where she stops.** The hovering stage then moves
  her to the point at her translational rate command's speed (30 kt), slowing
  at her own rate. This is what its comment always said it did.
- **Within 100 ft of the point she is held over it**
  (`Transition::held_within_ft`), and the hover law's place loop takes her
  the last of the way. Without this, moved at the speed she stops in, her
  hold was re-placed where she was at every step and she never settled.
- **Each part of that move keeps within its own limit**: 30 kt ahead, 30 kt
  aft, 20 kt to the side, with its direction kept. Asked 30 kt along the
  bearing, she was moved 30 kt sideways to a point abeam. That code had
  never run before, because the hold sat on the point from the start.
- **`glideslope_cli fly-plan` no longer reads past a plan's waypoints.** A
  vertical landing's point is one more waypoint than the plan wrote
  (`Controller::to_its_point`), and AddressSanitizer stopped fly-plan there
  (a heap-use-after-free). It was found flying this plan. Its last line now
  names the point she is flying to, not "the end".

A turn to face a far point before moving to it was tried as well. It was
taken out: without it she still lands, moved back at 30 kt aft, so no test
showed it was needed.

## The verification

- `an_f35b_planned_to_climb_out_at_250_kt_and_land_vertically_past_where_she_stops_is_landed_there`
  (tests/cmake/planned_vertical_landing.cmake) passes. The server's AI plans
  her from a recording holding that plan and flies her at her
  `vertical_landing` loading, 37,530 lb. She **landed 0.0 m from
  CENTENNIAL at 3.0 ft/s**, 78.2 s after her hover began (30 s asked), and
  nothing was wrecked.
  - The recording, tests/data/copilot/centennial-park-fast-climbout-anthropic.jsonl,
    is centennial-park-vertically-anthropic.jsonl with its answer's text
    replaced by hand with Sonnet's plan. The recording that caught the plan
    was made again over before it was kept. It holds no key: it is made
    from a committed recording, and was searched as the others were.
- `the_cli_flies_a_plan_on_past_its_last_waypoint_to_its_vertical_landing`
  flies the same plan (tests/data/plans/) for a minute with fly-plan: past
  BONDI_JCT and on to CENTENNIAL.
- `the_f35b_moved_to_a_point_in_the_hover_keeps_within_her_speed_limits_ahead_aft_and_to_the_side`
  (tests/unit/test_figures.cpp) hovers her at 150 ft and asks her over a
  point 1,500 ft away on each of 4 of 4 sides. At most she went 30.8 kt
  ahead, 30.7 aft and 20.1 to the side, each within 2 kt of its limit, and
  she was held over the point within 10 ft in 69-84 s.
- The 48 tests on hovers, vertical landings and the transition law pass,
  among them:
  - `a_client_taking_over_an_ai_f35b_hovering_predicts_her_from_the_servers_law_state`;
  - the planner's own Centennial Park landing: 0.0 m, 3.0 ft/s, as before.

**Seen red:**

- With transition.cpp as on main, the new server test failed, the aircraft
  a wreck ("hit the ground", then "struck the ground" each time she flew
  again).
- With cli/main.cpp as on main, the fly-plan test failed in linux-debug,
  the sanitized build: AddressSanitizer, heap-use-after-free. A build
  without the sanitizer may read past the end and still pass.
- Without the scaling to each limit, the unit test failed: 29.8 kt to the
  side, for the point 90 degrees off her nose.
- Without the 100 ft hold, the take-over test failed. The AI's F-35B hovered
  over its point but never stayed under 0.5 m/s for the 3 s the take-over
  waits for. After 313 s she ran out of fuel and fell.

## Limits

- Her fly-back is still a hover flown at 30 kt over a few kilometres: here
  it took about 4 minutes from a 3.2 km overshoot. A plan whose last leg
  is shorter than she stops in is not refused, nor is the waypoint moved.
  She flies past and comes back.
- The selftest hash does not move: linux-debug `5b8493497b1073e2`, as on
  main. It flies the C172P, which has no lift system.
