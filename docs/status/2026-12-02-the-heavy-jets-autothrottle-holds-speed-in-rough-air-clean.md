### The heavy jets' autothrottle holds speed in rough air, clean, 2026-12-02

**What was wrong.** At 4,000 ft in moderate turbulence, gear up, the A380 held
her speed 5.2 kt slow and the 747-400 2.6 kt, their throttles barely reaching
idle or full (2026-12-02, the airborne-gear item). Measured, not guessed: the
autothrottle's integral (autopilot.cpp) wound only when the throttle was
exactly where its law asked (`next == wanted`), that is when its rate limit,
a quarter of its travel a second, did not bind at all. In that air the
throttle is always chasing the gusts, and the integral moved in 1 to 2% of
the steps (A380 99% frozen, 747-400 98%). The integral is what holds the
throttle a speed needs; frozen, the proportional term held it instead, from a
steady error. The A380's integral sat at 0.20 while she flew on a mean
throttle of 0.565: 0.36 of throttle from the proportional term, at 0.08 a
knot, is 4.6 kt slow. Gear down, the extra drag moved her trim throttle
nearer where the integral had stopped, which hid most of it (0.8 and 0.4 kt).
Not a spool lag or an asymmetry in how gusts are answered: no heavy jet has
a `throttle_lag_s`, and the A380 was as slow in the steps the integral wound
(-4.99 kt on average) as in those it did not (-5.15).

**What changed.** `src/sim/autopilot.cpp`: the integral now winds unless the
throttle is more than a second of its travel behind what is asked
(`throttle_integral_behind`, 0.25), or at a stop and asked further. A second
behind still freezes it through a change of speed asked, where the throttle
runs to its stop seconds behind and an integral wound all that time would
overshoot - the anti-windup it was for. The gains are not per aircraft and
are not changed; nothing is data.

**Tried.** Mean off the speed asked (linux-release), A380 / 747-400: wound
whenever not pushed at a stop, its error clamped to 3, 5 or 10 kt: -0.50 /
-0.41, -0.32 / -0.25, -0.30 / -0.22; wound within a tenth of travel behind:
-0.51 / -0.59; within a quarter (written): -0.30 / -0.31. The quarter keeps
the old freeze for large transients and fixes the bias as well as any.
Research: anti-windup by stopping the integral only at actuator saturation,
or by back-calculation, is the textbook pair; stopping it on a binding rate
limit was neither. Real autothrottles answer rough air by doing less
(US 4,277,041 disconnects its Mach error and rate terms in turbulence; the
SKYbrary autothrust article: many manufacturers recommend disconnecting it
in moderate or worse turbulence) - not changed here.

**Figures**, the speed-hold test
(`the_autopilot_holds_five_classes_speeds_in_moderate_turbulence_to_their_measured_spread`),
three minutes after one to settle; linux-debug, linux-release and an
x86-64-v2 release build agree to the digit for the jets:

| aircraft | spread kt | RMS kt | mean kt | reversals | idle s | full s |
|---|---|---|---|---|---|---|
| 747-400 | 24.86 (was 21.81) | 3.77 (4.33) | -0.31 (-2.63) | 208 (211) | 2.7 | 2.9 |
| A380 | 23.02 (21.30) | 3.84 (6.33) | -0.30 (-5.15) | 192 (212) | 6.9 | 8.6 |
| Learjet 35A | 26.47-26.49 (22.69-23.03) | 3.69 (3.90-3.95) | -0.25 to -0.26 (-1.90 to -2.12) | 196-198 (207) | 4.1-4.2 | 0.0 |
| Mosquito | 25.93-26.28 (22.52-22.79) | 4.56-4.59 (4.96-5.02) | -1.18 to -1.22 (-3.24 to -3.32) | 177-191 (178-180) | 0.7-0.8 | 17.7-18.7 |
| C172P | 19.10-19.17 (17.11-17.35) | 3.22-3.23 (3.09-3.11) | -0.98 (+0.37) | 213-219 (253-259) | 0.0 | 78.7-78.8 |

Spread rose 2 to 4 kt: the old proportional bias held more throttle in
hand. The C172P is at full throttle 79 s of the 180 (68 before): she has
not the power for 100 kt at 4,000 ft through those gusts, and her +0.37
before was her integral frozen high, not a better hold; her RMS rose 4%.

**The test's bounds**, set back from the worst of the three builds as before
(RMS 5% over, reversals 10%): RMS 3.77, 3.84, 3.69, 4.59, 3.23; reversals
208, 192, 198, 191, 219. New: **the mean off is held**, either way - under
1 kt for the 747-400, the A380 and the Learjet (the item's bound), and 10%
over what they measure for the Mosquito (1.22) and the C172P (0.98), named
in the test with the reason: they run out of throttle.

**Seen red.** With autopilot.cpp put back as it was and the new test, it
failed on the mean, first: "747-400 held her speed -2.632244 kt off the
speed asked on average (at most 1.000000 either way)". The fix put back, it
passes in all three builds.

**Other tests.** 439 unit tests whose names touch the autopilot, speed,
throttle, approaches, climbs, holds, finals and levels (every test in
test_autopilot.cpp among them) were run in linux-release before and after:
all pass (2 skipped, file-locking tests, as before). 69 printed different
figures, none past its bound; the largest moves: slowed from cruise into a
climb, the C172P's slowest 74.2 to 73.8 kt against 75.4 asked (bound 2 kt
under) and the F-22A's 229.6 to 231.6; the B-2A handed over at lift-off
climbed to 838 ft at most (758), ending at 501 as before; in turbulence,
the 737-300's slowest on approach 129.5 to 125.6 kt with no trim held; the
others moved by tenths - separation (circuit and straight-in), crosswind
heading holds, waypoint turns and stall recoveries. The rest of the suite
is CI's.

**Selftest hash.** Not moved, a94a3d8df2f6923b before and after, its whole
output identical: the selftest flies a fixed input log, not the autopilot.
