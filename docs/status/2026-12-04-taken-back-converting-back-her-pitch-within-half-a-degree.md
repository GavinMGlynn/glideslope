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

- `tools/make_f35b.py`: her nozzle and her fan's vanes are JSBSim
  kinematics moving at their rates (`swivel`), where they were rate-limited
  actuators. The rates and stops are the same: the nozzle covers 0 to 95
  degrees in 2.5 s (38 degrees a second), and the vanes cover 41.75 to 104
  degrees in 1.55625 s (40 degrees a second). A kinematic reads its position
  back from its output at every step, so a replay puts it back exactly.
  The vanes' output is declared at their first command (90 degrees), where
  the actuator used to leap to on its first step. The assets were rewritten
  by the script.
- glideslope_cli records the step each input began at (`note_began`),
  including while the AI flies her. It keeps these from the newest input
  the server says it applied. A prediction begun on a **law told** whose
  input is not among the steps kept is flown from that input's step plus
  `steps_into` up to now: 24 steps here. This is for a law's start alone.
  When an AI's c172p was taken over and caught up this way, it stepped
  22 m on the screen (CI, `a_player_takes_over_an_ai_aircraft_with_no_step_...`).
- **Tried first and dropped:** seating the actuators with a trim run of her
  flight-control system at every replay. That run also snapped her gear and
  reset her filters, and CI went red: test #119 was a step off in stage
  (also seen in a local `-march=x86-64-v2` build), #124's gear was 0.94
  apart, and Windows still had 0.745 degree.

**Verification.** server_stovl_take_over.cmake now holds every scene's
predicted pitch to half a degree (it was 1.5 for selector off).

- **Seen red** before any fix, linux-debug: `..._with_her_selector_off_...`
  failed, "her predicted pitch was 0.933 degrees off the server's, over 500".
- **Each fix alone**: the catch-up alone gave 0.964 degree (red).
- **Both fixes**: green.
  - Selector off: 0.030 degree; worst place 0.005 m, median under 1 mm,
    over 1,487 updates.
  - Selector on: 0.002 degree.
- **She flies as before**: the STOVL prediction tests (ctest 100 to 125,
  #119 and #124 among them) are green on linux-debug and on a local
  `-march=x86-64-v2` build. So are the F-35B's take-over and take-back
  scenes, and the take-over-with-no-step test.

**Limits, named.** The windowed client begins its prediction on the law
told without catching up (`Flight::adopt`), so its law is still a round trip
behind. That is a new Phase 12c item. Other models' rate-limited actuators
and lag filters are still replayed from the newest step's memory, as
before.

**The selftest hash**: linux-debug `5b8493497b1073e2`, unmoved. The
selftest flies the c172p, whose model is untouched.
