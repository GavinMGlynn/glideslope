# Every replay restores the manifold pressure, and the integrators that answer it (2026-12-08)

**The item** (Phase 12c, found 2026-12-05): a client flying steps again did
not put back a piston's manifold pressure, because with it put back the S.23's
engine, stopped on the server, wound down 70 rpm apart from flown once, over
the test's 63.5 bound, and nobody knew why.

**The cause.** The S.23's boost is held by four integrators, one an engine,
that trim her throttles on the manifold pressure. A replay put none of them
back: JSBSim ties what sets an integrator's sum beneath its output, so the
output has a child, and the walk that gathers her flight controls' values
takes it for a branch, not a value. Every replay wound them on again. With the
manifold left alone too, the two wandered together and nearly cancelled (2.0
rpm); with it put back they did not. Her flaps' motor had the same fault,
mended alone on 2026-11-30.

**What changed.** `Aircraft::replay_state` keeps every integrator of her flight
controls - its output, its sum and its last input, read from JSBSim's own
members - and `set_replay_state` puts them back, and each piston's manifold
pressure always (`put_manifold` is gone). Two aircraft have them: the S.23,
seven (four boost, her flaps, two sums of fuel), and the F-22A, three (her roll,
yaw and pitch rates). Not kept are the S.23's outside `fcs/`: her battery's
drain, her hull's angle to the waves and her autopilots' `<pid>`s.

**And her filters and actuators, all at one step** (#523's full run,
48000293550). With the integrators alone put back, Ubuntu debug's
`a_players_f22a_untouched_against_a_server_held_up_every_second_...` failed: an
update 81 mm off the path her prediction flew, over 60. Here it was 40 to 56 mm
in eight runs, 1 mm with the integrators left as before, and **it grew**: 0.3 mm
early on, 57 mm after 26 s. Her integrators went back to the step flown from, and
her filters and actuators stayed where the newest step had left them. Each
filter's last input and output, and each actuator's lag, rate limit and
hysteresis, are kept and put back too: eight filters (the F-22A's four; a washout
each of the A380's, the B-2's, the F-35B's and the Learjet's) and the F-22A's nine
actuators. The same flight is now 9 to 11 mm off in its first ten seconds -
glideslope_cli begins without the server's `GIVEN_STATE` - and 0.5 mm in every ten
seconds after, for two minutes.

**The sum, not the output** (the review of #523). An integrator's output is
clipped and its sum is not. The F-22A's guard against winding past the clip acts
only outside it, so with her pedal held her yaw rate's sum went to 1.61 where
her stop is 0.436. First written, this change put the sum at the output, and
pedalled the other way her prediction came off the stop 2.6 s early.

**Protocol 30 (`1E`)**: those values go in `GIVEN_STATE` too, which a client of
29 would refuse the count of. It also marks the air of the same day's change
to the ground's lift
(2026-12-08-ground-arriving-in-flight-comes-in-over-seconds.md), which the two
ends must fly alike.

**Verification** (linux-debug).

- `an_engine_stopped_on_the_server_winds_down_in_a_prediction_put_right_as_it_does_flown_once_in_every_aircraft`,
  35 engines of 16 aircraft: the S.23's 1.5 rpm apart (1.97 with the sums put at their outputs). The test now
  holds every integrator, and counts ten. **Seen red** with the manifold
  put back and the integrators' sums not: 70.008 rpm.

| integrator, engine 0 stopped | moved, flown once | apart, sums not put back | apart now |
| --- | --- | --- | --- |
| S.23 boost, the four | 0.141 to 0.157 | 0.208 to 0.221 | 0.0038 to 0.0045 |
| S.23 engines' fuel, lb | 0.282 | 1.429 | 0.003 |
| S.23 flaps' motor | 0.033 | 0.0002 | 0.0000 |
| F-22A yaw rate | 0.0154 | 0.0351 | 0.0002 |
| F-22A roll rate | 0.0692 | 0.0121 | 0.0002 |
| F-22A pitch rate | 0.0034 | 0.0010 | 0.0001 |

  The F-22A's spools are 0.000 points apart, where they were 2.184. **Seen red**
  with the filters and actuators not put back: her roll rate's 0.0083 from flown
  once. Her pitch rate's and the S.23's flaps' bounds there hold either way; the
  next test is what holds those.
- `every_integrator_filter_and_actuator_of_the_flight_controls_put_back_is_exactly_where_it_was`:
  ten integrators, eight filters and nine actuators, 72 values, each put an
  eighth off where it was before it is put back (flown alone, 43 move). **Seen red** with the integrators' sums not put back
  ("roll-rate-integrator/sum: put back at -0.012031, not 0.079723"), and with
  the filters and actuators not ("a380 fcs/yaw-rate-washout/last-input: put back
  at 0.078963, not -0.031772"), and with the F-22A's ground modes alone not
  ("yaw-ground-mode/lag-input: put an eighth off where it was, and read there").
- `an_f22as_yaw_integrator_wound_past_its_stop_comes_off_it_in_a_prediction_as_flown_once`:
  off the stop at step 954 both, and 0.0013 apart at most after. **Seen red** with
  the sum put at its output (636), not put back (1116), and with the filters and
  actuators not put back (0.303 apart).

**Found by it: a C172P's cruise was 10 cm/s off for the same want.** The
client-and-server engine-stopped tests (server_engine_prediction.cmake), each
run three times with the manifold put back and three without, the median
speed error where she was, mm/s:

| | before the stop, without | with | after the stop, without | with |
| --- | --- | --- | --- | --- |
| on time, 500 ms round trip | 100 | 1.2 to 1.6 | 4.7 | 4.8 to 4.9 |
| the server at 0.6 of real time | 79 to 80 | 1.0 to 1.5 | 2.7 | 3.7 |
| the server held up | 106 to 111 | 3.1 to 3.6 | 6.3 to 7.6 | 4.7 to 5.5 |

Slowed, after the stop is 1 mm/s farther off than it was; why was not looked
into. The tests held "after" to half again "before", which failed once before
was nearly nought. They now hold before to 5 cm/s, and after to half again
before or 2 cm/s, whichever is more (and so to 7.5 cm/s at most, where it was
10). **Seen red**, each reverted: the manifold
not put back, "with the engine running ... 789", 1006 and 1088 tenths of a mm/s;
the server's stop not flown here, 2295, 3732 and 4711 after it. The other 131
prediction, protocol, take-over, take-back and joining tests run with them, the
window client's among them, passed.

**Not changed**: `Aircraft::capture` and `restore`, which only the tests use,
walk her properties the same way and so leave out every integrator but the
flaps' (read in the code, not measured).

**After the review's fixes**: the 94 prediction, take-over, take-back, joining,
protocol and engine-stopped tests named for them, linux-debug: 94 of 94 passed.

**On the full run** (48000293550): Rocky 9's, Ubuntu's and Windows' tests failed
`every_set_of_controls_a_test_makes_from_nothing_states_its_gear_or_is_named_as_never_flown`:
the new F-22A test did not state her gear. It is up now, as she is started, and
the figures above are with it up.
