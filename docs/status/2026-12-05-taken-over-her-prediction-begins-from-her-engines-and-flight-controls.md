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
  through an explicit instantiation naming the private member, and put on
  an aircraft taken over (sim::Aircraft::put_manifold) - **not in every
  replay**: put back at every word too, the S.23's engines stopped on the
  server wound down 70.0 rpm apart from flown once against the test's 63.5
  bound, where 2.0 without
  (`an_engine_stopped_on_the_server_winds_down_in_a_prediction_put_right_as_it_does_flown_once_in_every_aircraft`,
  red, found in the review round); the cause is not found, so replays are
  as they were.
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

**From #489's review** (one round):

1. **Given to fly by a person only.** The server says `GIVEN_STATE` only when
   it gives her to a person; the client waited for one at every join, so on
   a key whose aircraft the AI flies - another session of the key having
   handed her over, or joining again in her - it waited for ever and flew
   alone. client::Online::joined_by now waits only where the update says a
   person flies her, as the server sends. New test
   `the_client_with_the_window_joining_on_a_key_whose_aircraft_the_ai_flies_is_given_her`
   (client_joins_ai_flown.cmake): A, the command-line client, hands its
   aircraft to the AI and leaves without a goodbye; the window client joins
   on its key. **Seen red** with the wait put back for every join: "the
   server gave this client no aircraft; flying alone".
2. **None to say.** Where the server cannot write hers, or cannot queue
   every part (each send now checked), it sends a part of no parts, says
   so, and her client begins her on its own and says so. TRANSPORT.md gives
   it; `a_given_state_of_none_to_say_is_heard_as_none`.
3. **The first join puts it on her** (it waited for it and did not).
4. **Joining keeps the newest word's motion**: the given state keeps its
   own step and motion (Joined::given), and a take-over is flown on to now
   from them (Prediction::adopt); a join or joining again begins at the
   newest word's motion with the engines and flight controls of the given
   step - at most the levers' asking, a second or so, older: the comments
   saying "the newest word" are true again, and the cost is that age of
   her engines' and actuators' state, which the next words put right.
5. **Her flaps are in it**: `flaps_at` is no longer put on over a given
   state, on any path.
6. The WIP's ride-along of every session on the key at a take-over is
   removed: not needed (the client asks her levers, as before).
7. TRANSPORT.md: a part's header is 18 bytes.
8. **Phase**: a reader refuses a phase past `06`; a client's model refuses
   one its engine has none of - past 4 for a turboprop, any for a piston
   (sim::Aircraft::set_replay_state).
9. `every_refusal_the_document_lists_for_a_given_state_is_refused`: one
   crafted part for each of the document's 16 listed refusals, the count
   read from the document. The 16-aircraft test reads her state back from
   the other aircraft in full - every number exact but a flight-control
   value to 1e-15 (the 747-400's `fcs[0]/rudder-pos-rad[0]` reads back one
   rounding off) - and settles her accelerations on another flown
   otherwise within 16 runs: 9 at most.

**The figures after the review round**: 0.0003 m with her levers apart, as
alike; without her given state 0.0240 m (0.0287 m when replays put the
manifold back too). Selftest hash 5b8493497b1073e2, unmoved.

**Left open**: replays restoring the manifold pressure is a 12c tail in the
plan ("Every piston replay restores her manifold pressure"), to be closed on
the S.23 engine-stopped figure explained or within its 63.5 rpm bound.
