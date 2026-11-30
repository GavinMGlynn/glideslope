### The F-22's checklist flap lines are checked in flight, 2026-12-01

**What was missing.** The F-22A has no flap lever: her flight computer
(`fcs/tef-pos` in her model) runs her trailing-edge flaps full down below
180 kt and Mach 0.4, in steps to nought at 255 kt or Mach 0.6, through a
kinematic that runs half their travel in 3 s. The reach test
(`every_checklist_band_is_one_its_aeroplanes_controls_can_reach`) works
levers standing still, so since 2026-11-30 it leaves her four flap lines
(take-off, climb, cruise, approach) alone as states of the flight, and
nothing checked them.

**Now.** `a_flight_computers_flaps_meet_every_checklist_flap_line_across_the_speeds_its_phase_is_flown_at`
(tests/unit/test_checklist.cpp) flies her, by steps, and holds each flap
line to its band at every step she is inside that line's speeds. The speeds
are the line's own phase's, read from the same checklist: the climb's 300 to
420 kt, the cruise's Mach 1.4 to 1.8 between 30,000 and 50,000 ft, the
approach's 150 to 180 kt, and for the take-off from rest to the 130 kt its
own airspeed check eases the nose up at. Her flights: five seconds standing
at idle and the take-off run to 140 kt on full power; at 3,000 ft on the
autopilot from 150 kt out to 420 (gear up) and back to 165 (gear down),
across 180 and 255 kt both ways; and supercruise held at 40,000 ft and
528 kt calibrated (Mach 1.6).

A step at which the flaps moved is not held to the band but is counted, and
a line whose speeds hold them moving for more than one second fails. What
it covers today: one step (0.01 s), on the approach line, slowing through
180 kt. The climb line has none: accelerating at 3,000 ft, her flaps are
fully in at about 297 kt, 3 kt before the climb's speeds begin.

Coverage is asserted. Every roster aircraft's flap lines are walked. Those
on a model with a flap lever are left to the reach test (counted, and
required to be some). Those with no lever must number four, all of them
the F-22's, each inside its speeds for at least ten seconds. A lever-less
aircraft with flap lines and no flight written for it fails, named.

Measured (linux-release): take-off 13.9 s inside its speeds, flaps 30.00°;
climb 94.5 s, 0.00°; cruise 60.0 s, 0.00°; approach 132.8 s, 30.00°
(plus the one step with them still settling at 180.2 kt). The test runs
in 0.7 s on linux-release and 7.2 s on linux-debug, and it is costed 1
until CI measures it.

**Seen red.** In the build's copy of `f22.checklist`, the approach band was
set to 25 to 29.5. The test failed: `out of its band for 15930 steps`. The
cruise line was then set to 1 to 30, and it failed: `out of its band for
7200 steps`. Both were reverted, and it passed again. Then a lag was
injected into the build's copy of her model. With her flap schedule's
speeds moved up 30 kt, the climb line failed with its flaps running 2.08 s
inside its speeds. With her flaps running three times slower (9 s per half
travel), the climb failed at 11.25 s and the approach at 4.84 s. Each was
reverted, the copy was checked identical to `assets/`, and the test passed.

No simulation code changed, and the selftest hash is untouched.
