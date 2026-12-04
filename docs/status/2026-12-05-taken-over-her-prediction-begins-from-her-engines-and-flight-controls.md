### Taken over, her prediction begins from her engines and flight controls, 2026-12-05

The Phase 12c item "Taken over, her prediction flies on from the server's
word on the stick last sent" (found 2026-12-02), on the owner's decision of
2026-12-05: option (a), the server says her engine and flight-control state
at a take-over, rather than closing on the measured 2.4 cm first correction.
**Not ticked**: where her levers are never said (given up after a minute),
the window client's stick and prediction are still not put at them; that
part stays open in the plan.

**What was wrong.** Taken over, her prediction was begun from the server's
word on her motion alone, on the client's own model - the aircraft it left.
Three things of the aircraft left's went on flying her:

1. **The stick last sent**, for a latency's worth of steps, where the server
   holds her on her levers until the client's next input. The prediction now
   flies what the server holds her on (her levers as told, the last input
   for the rest) on every step flown on an input sent before the take-over
   (sim::Prediction::HeldUntil, `held_until_after`) - the WIP of 2026-12-03.
2. **Her engines and flight controls** (sim::ReplayState): propeller rpm,
   spools, every actuator's and kinematic's position, every filter's output,
   tanks - and **a piston's manifold pressure**, which JSBSim lags a second
   behind the throttle in a private member (FGPiston's `TMAP`) that
   ReplayState did not carry. A C172P left on 0.3 throttle began the one
   taken over (0.8) at 23 kPa of manifold where the server's had 61 kPa.
3. **Her accelerations**: JSBSim reads alphadot from the run before's
   accelerations, so a motion set kept the aircraft left's - left pitching
   up on 0.4 elevator, the new one began with 0.10 rad/s of alphadot where
   the server's had 0.0013, her pitch rate 0.09 rad/s apart a step on.

**What changed.**

- **Protocol 28 (`1C`), `GIVEN_STATE`** (message `11`): the server says her
  ReplayState, self-contained with its step, newest input and own motion as
  `LAW_STATE` is, in the pass that gives her - joining, joining again,
  taking over or back - in as many parts as it takes (the S.23's 160 and the
  F-22A's 155 values do not fit one message; the most is 2 parts).
  net::Told gathers the parts of one aircraft's one step, and starts again
  at a part of another. TRANSPORT.md gives it byte for byte with its
  refusals; THREATS.md names it server-only. The window client
  (client::Online::joined_by) does not take an aircraft up until it has the
  whole, and begins from its step and motion; Flight puts it on her
  (`put_given`), whichever way she is begun. glideslope_cli ignores it.
- ReplayState carries a piston's manifold pressure (`manifold_pa`), reached
  through an explicit instantiation naming the private member - so every
  replay now begins from it too.
- sim::Aircraft::settle_accelerations: the clock-stopped run `set_motion`
  does, repeated until alphadot moves less than 1e-9 rad/s (at most 16),
  done when a given state is put on.
- **Joining again, the first input is flown at once**, as a session's first:
  its number carries on from the old session's, so `sequence_ == 1` never
  held, and the prediction flew the old aircraft's stick for the ticks owed
  where the server held her on her start (scratchpad note of 2026-12-04).
- **Joining again, the counts of what was told start from nought**: the new
  session's net::Told is fresh, and the counts of `LAW_STATE`s and
  `GIVEN_STATE`s taken up were the old session's - the window client joining
  again waited for more than the new server had said, and never took the
  new aircraft up (seen in client_rejoin_stick.cmake's four tests, red, on
  the first build of this change). `LAW_STATE`'s count had the same fault,
  unseen: no test joins an F-35B again.
- **Each part at most 1,024 bytes**: written first to `most_message_bytes`
  (1,218), an S.23's first part, sealed, was 1,257 bytes, past the socket's
  1,232 - refused and sent again for ever, and the window client joining an
  S.23 never given her (client_swaps_flaps_moving.cmake's S.23 rejoin, red).
  `most_message_bytes` counts the envelope and the reliable header but not
  the sealing (24 bytes) or the inside byte: a reliable body has 1,193, not
  1,218. The largest other at its limits is `WEATHER_ALOFT`, 1,094 bytes, inside
  it; a tail in the plan says so.

**Verification.**

- `a_take_overs_first_correction_is_no_larger_with_her_levers_differing_from_the_stick_left_than_with_them_alike`
  (test_prediction.cpp), the WIP's red test: 0.0003 m with her levers apart
  from the stick left (throttle, stick, pedals, trim and flaps), 0.0003 m
  alike; bound alike + 1 mm. Asserts too that without the given state it is
  over 10 mm more: 0.0287 m. **Seen red**: with `put_given` returning before
  putting anything, 0.0287 m against 0.0011 m alike, both checks failing;
  reverted. Each part alone (diagnosed one control at a time): elevator
  0.0101 m to 0.0003 m (accelerations), throttle 0.0158 to 0.0003 m
  (manifold pressure), pitch trim 0.0128 to 0.0003 m. The C172P alone flies
  it, named in the test.
- `every_aircrafts_engines_and_flight_controls_go_over_the_wire_and_onto_her_exactly`:
  all 16 catalogue aircraft, asserted against the catalogue's count - written,
  gathered whole, heard exactly, put on another of her model.
- `a_given_states_every_number_is_read_exactly_or_refused` (16 `f64`s, each
  NaN and infinity refused; a tank below nought, a value not said that is
  not nought, nine engines, 33 tanks, 1025 values) and
  `her_engines_and_flight_controls_said_in_parts_are_gathered_whole_and_only_whole`.
- Every message test walks `GIVEN_STATE` (17 kinds); the version tests,
  the document's client and server_gearstick.cmake moved to `1C`.
- client_rejoin_stick.cmake (both pilots) asserts the first input since
  joining again was flown at once.
- `glideslope_cli selftest` hash 5b8493497b1073e2, unmoved: it flies no
  prediction.
