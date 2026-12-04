### Taken back converting back, her predicted pitch within half a degree, 2026-12-04

The Phase 12c item "Taken back mid-way converting back, her predicted pitch
is 0.93 degree off", the limit #498 left
(2026-12-04-taken-back-converting-back-she-goes-as-her-selector-says.md).

**What was wrong.** Two things, found by printing the server's law and
the client's law step by step (both prints since removed).

- **Her nozzle's rate limit ran on from the newest step at every replay.**
  JSBSim keeps an actuator's last rate-limited output in a member that no
  property sets, so `Aircraft::set_replay_state` put the nozzle's position
  back but not its rate limit's memory. Converting back, the nozzle swings
  aft at 38 degrees a second. Each replay started it from where the newest
  step had left it, a round trip ahead. At the same door position the
  prediction's nozzle was at 18.9 degrees where the server's was at 41.0.
  The thrust line moved aft early and her pitch rose too soon.
- **Her prediction, begun on the law told, flew none of the steps since.**
  glideslope_cli cleared the steps it had kept when she was taken back. The
  server's last applied input was from before the hand-over, so it was not
  among them: "0 steps caught up". Her law was then a round trip (24 steps)
  behind the server's. Its speed asked was 0.6 kt low for the whole
  conversion, and the conversion back began 0.2 s late.

**What changed.**

- `Aircraft::set_replay_state`: on an aircraft with a lift system, her
  actuators are seated where they were put back (`seat_lift_system`, as a
  take-over seats them), with the commands she had. The one trim run of her
  flight-control system that seats them also starts her other filters
  afresh (the F-35B's yaw-rate washout), as a take-over's does. Both clients
  get this, since both replay through `sim::Prediction`.
- glideslope_cli records the step each input began at (`note_began`),
  including while the AI flies her. It keeps these from the newest input
  the server says it applied. A prediction begun on a word whose input is
  not among the steps kept is flown from that input's step plus
  `steps_into` up to now: 24 steps here.

**Verification.** server_stovl_take_over.cmake now holds every scene's
predicted pitch to half a degree (it was 1.5 for selector off).

- **Seen red** before the fix, linux-debug: `..._with_her_selector_off_...`
  failed, "her predicted pitch was 0.933 degrees off the server's, over 500".
- **Each fix alone**: the catch-up alone gave 0.964 (still red); the
  actuators alone gave 0.298 (green, but not by much). Both together:
  - selector off: 0.033 degree, worst place 0.011 m, median 1 mm, over
    1,490 updates;
  - selector on: 0.001 degree.
- The STOVL prediction unit tests (ctest 100 to 125, among them
  `a_stovl_prediction_put_back_to_its_own_state_flies_again_to_exactly_where_it_was`)
  are green.

**Limits, named.** The windowed client begins its prediction on the law
told without catching up (`Flight::adopt`), so its law is still a round trip
behind. That is a new Phase 12c item. Other aircraft's actuators and lag
filters are still replayed from the newest step's memory, as before.

**The selftest hash**: linux-debug `5b8493497b1073e2`, unmoved. The c172p
has no lift system, and the selftest replays nothing.
