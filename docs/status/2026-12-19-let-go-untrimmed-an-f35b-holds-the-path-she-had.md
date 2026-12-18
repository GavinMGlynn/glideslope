### Let go untrimmed, an F-35B goes back to the path she had, 2026-12-19

Phase 12a: "Let go with her trim not her model's, an F-35B's path settles
off level". Closed: wing-borne at 200 KCAS with no trim, her stick let go,
she is within half a degree of the path she had when it was let go from 10 s
on, for a minute - 0.29 degrees at worst over 36 flights (below).

**What is still not true first.**
- **Nothing holds her speed.** Her lever does not move. Held on a climb of
  about a degree from 200 KCAS, she slows, and at 1,700 and 10,000 ft she
  stalls inside the minute. So in the test the climbing let-go is asserted
  only while she is over 150 KCAS; that lasted 23 s at the least. Held level
  or on a descent, she keeps her path the whole minute.
- **Her AI and autopilots still fly her stabilator, not through the law**,
  and **the law has no angle-of-attack limit** (plan items, as before).
- **The new gains are estimates**, as the law's others are: the path's time
  constant (1 / 0.3 s), the term in proportion (0.3 of the integrator's gain)
  and the stick's middle (a fiftieth of its travel). The real law's numbers
  are not public.
- **Measured on this machine's x86-64-v3 (FMA) release build alone.**

**What was wrong.** Her law (tools/make_f35b.py, `pitch_law`, 2026-12-17)
drove her stabilator through an integrator of the load factor her stick asks
less what her path's rate makes. Centred, it asked a path rate of nought, so
it held whatever path she had once the integrator had taken up the trim her
model needs. With no trim at 200 KCAS that took 1.6 degrees of her path,
some 600 ft a minute down, and she held that.

**What a flight-path hold does.** Searched: "fly-by-wire C* or gamma-dot
pitch control law stick free flight path hold integrator neutral speed
stability". A C* law gives neutral speed stability and neutral flight-path
stability (ICAS 2006, paper 557); a flight-path-angle-rate law "simply
maintains the current flight path vector without pilot input" ("C* - An
unknown star", Scribd; a secondary source). Her law is of that second kind,
and holding the path she has when let go is what such a law keeps. No F-35
document giving her own figure was found (the searches of 2026-12-17 are in
its status file).

**The change** (tools/make_f35b.py; the generated
assets/jsbsim/aircraft/f35b/f35b.xml):
- **Her path off the one she was let go on** (`fcs/pitch-law-path-off`): an
  integrator of her path's rate less the rate her stick asks, in radians.
  With her stick centred it is her path less the path she had when it came
  back to the middle. The law asks 0.3 of her speed over g of a g for each
  radian of it, so that she goes back to that path.
- **Reset while her stick is out of its middle** (more than 0.02 of its
  travel either way). First made without the reset, the path held was the
  one her stick had asked, not the one she flew: held a twentieth back for
  2 s with her trim taken off, she was let go 0.8 degrees up and went to
  3 degrees, her path asked.
- **Held** as the law's integrator is: reset off the law, held while JSBSim
  trims her, and held while the integrator is at its stop and the shortfall
  would take it further. Its trigger reads only what the step has already
  worked out, and the integrator's output, which she tells.
- **A term in proportion to the shortfall** (0.3 of the integrator's gain).
  With the path's term alone her path swung every 5 s, near undamped: 0.65
  degrees at 25,000 ft, ten seconds on, past the half-degree. More pitch-rate
  damping did not settle it (tried to 3 times). In proportion to her path's
  rate, worked out from her state's velocity, it does: it is not
  `accelerations/Nz`, the step-late figure that kept her trim from settling
  when the law was first made, and the law's weight is nought while JSBSim
  trims her. Every start still trims (each test asserts it).
- **Told**: her path off's sum is the sixth value her state updates tell her
  prediction (assets/aircraft/f35b.aircraft, `told`), the most the wire has
  room for. No protocol change: the count and six slots are as they were.
- The selftest flies the C172P; its hash does not move.

**Test** (tests/unit/test_figures.cpp):
`let_go_untrimmed_at_200_kcas_an_f35b_is_back_on_her_path_within_10_s_and_holds_it_a_minute`.
- Flown through a `Controller` and `sim::apply`, as a person's aircraft is,
  her law faded in (asserted). Begun level and trimmed at 200 KCAS over flat
  ground in calm air, flown 4 s; then her trim taken off and her stick let go
  at once, or held a twentieth forward or back for 2 s and let go (her path
  off level the way her stick asked, asserted). At every loading (4), at
  1,700, 10,000 and 25,000 ft: 36 flights, asserted.
- Her path is within 0.5 degree of the path she had at let-go from 10 s on,
  for a minute (the climbing let-go: while over 150 KCAS, 15 s at the least).
- Measured: 0.290 degrees at worst (short take-off loading, 1,700 ft, let go
  at once); let go climbing, held over 150 KCAS 23 s at the least.
- **Seen red** on today's code (#560's model put back in the build's data):
  "combat at 1700 ft, let go at once: her path 1.036650 degrees off the
  -0.020552 she had when let go".

**Other figures moved, and the tests that pin them** (linux-release, here):
- `wing_borne_with_her_stick_centred_trimmed_or_not_an_f35b_holds_her_flight_path_for_a_minute`:
  its bands tightened to what she now does.

  | flights | most off level | band | most off her height | band |
  |---|---|---|---|---|
  | trimmed (36) | 0.11 degrees (was 0.62) | 0.5 (was 1.0) | 12 ft (74) | 50 (150) |
  | trim at nought (36) | 1.05 (1.63) | 1.5 (2.0) | 30 ft (364) | 100 (450) |
  | converted back, let go (4) | 0.73 (2.91) | 1.25 (3.5) | 95 ft (840) | 200 (1,000) |

- The replay's tests count her law's third integrator:
  `every_integrator_filter_and_actuator_of_the_flight_controls_put_back_is_exactly_where_it_was`,
  13 integrators and 78 values held (47 moved; her path off is named among
  the sums that do not move there, reset as her stick is out of its middle
  throughout), and
  `an_engine_stopped_on_the_server_winds_down_in_a_prediction_put_right_as_it_does_flown_once_in_every_aircraft`,
  13 integrators held. The told tests count six values:
  `every_value_an_aircrafts_catalogue_tells_is_one_her_replay_keeps`,
  `an_f35bs_pitch_law_told_by_the_servers_word_is_put_on_her_prediction_which_then_flies_the_servers`,
  `an_f35b_started_again_begins_her_pitch_law_afresh`.

**Run here** (linux-release, x86-64-v3 FMA): 282 tests
(`-R "f35b|stovl|hover|convert|vertical|wing_borne|told|pitch_law|a_state_packet|a_law_state|given_state|transport_document|gearstick|protocol_version|let_go_untrimmed|integrator_filter_and_actuator|winds_down_in_a_prediction|committed"`),
the multi-process F-35B tests among them: 277 passed, 3 skipped (no copilot
key), and the two replay counts failed, as above; counted again, both pass.
`compiles_clean_under_clang`: passed. **No linux-debug build here**: this
worktree had none, so it was pushed with `GLIDESLOPE_PUSH_QUICK=0` and the
pre-push hook built and ran nothing; the debug builds are CI's.

**CI costs.** The new test is in every cost table, estimated until a green
run measures it, at its local share of
`wing_borne_with_her_stick_centred_trimmed_or_not_an_f35b_holds_her_flight_path_for_a_minute`
(3.66 s against 9.29 here): 4 s on linux-release, 96 on linux-debug, 5 on
macOS release, 17 on macOS debug, 17 on Windows release, 47 on Windows
debug, 12 on Windows clang.
