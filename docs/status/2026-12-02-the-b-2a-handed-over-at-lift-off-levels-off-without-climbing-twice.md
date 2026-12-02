### The B-2A handed over at lift-off levels off without climbing twice, 2026-12-02

**What was wrong.** Handed to the AI on the step her wheels left the runway,
the B-2A was climbed out by the take-off's law to 500 ft and handed to the
autopilot about 20 ft past it, at 241 kt and 3,800 ft/min (her take-off law
had pitched her from 6 to 12 degrees in the last three seconds, the speed at
her climb speed and her throttle at 0.99). The autopilot held her height,
500 ft. Traced every half second in linux-release, she went to 751 ft on the
pitch rate alone (3 deg/s, 13.9 degrees down to level), and then climbed a
second time: her pitch asked rose from 3.8 to 9.0 degrees at 28 to 30 s, she
climbed again at up to 1,540 ft/min, and topped out at 838 ft.

**The cause** was the climb loop's integral, seeded on the autopilot's first
step (`seed_climb_`, `src/sim/autopilot.cpp`) as her pitch less the
proportional part of the climb asked over the climb she had, so that the
first pitch wanted is her pitch. Climbing far faster than asked, that is her
pitch *plus* 0.004 deg per ft/min she must lose: 11.4 + 0.004 x 3,815 = 26.6,
clamped to the envelope's top, 15 degrees - the integral of a steep climb,
for a level flight that wants 2. The command walked down at the pitch rate,
the integral was not wound while it walked, and as her climb came off the
proportional part shrank and the integral's 15 degrees raised her nose
again. #481 (the autothrottle's integral winding while the throttle chases)
only moved the first overshoot by a few feet, which is why it showed there:
758 before it, 838 after.

**What changed.** `src/sim/autopilot.cpp`: asked for less climb than she
has (`climb_fpm > climb_wanted`), the integral is seeded at the pitch that
climb wants: her angle of attack times the cosine of her bank, plus the path
of the climb asked through the air (asin of it over true airspeed) - the
speed law's own pitch-to-path relation, the attitude at the angle of attack
she has. It is taken from the air, not from her climb over the ground: as
first written it was her pitch less the path of her inertial climb
(`h-dot`), which takes an updraft for a climb and seeds a hand-over in one
nose-down by the updraft's angle (the third review of #483; below). That is
not only a climb faster than asked: it is
also a level hand-over above the height held, and a level one with a descent
asked, and every take-off's level-off at its lead. Asked for more (a dive
asked to climb, a level hand-over below its height) or for the climb she has
(level and asked to hold; an eased climb), the seed is as before. The
command still walks from her pitch at the pitch rate; nothing steps.

**Why not the other side too** (the review of #483 asked for it, on the
grounds that the old seed has the wrong sign there and would pitch a dive
deeper to the -10 degree clamp). The sign is wrong there, but measured it
never asks the nose the wrong way: clamped at -10, the integral is where the
pitch wanted is above a dive's nose, and it winds up at 0.002 deg/s for each
ft/min short, 5 deg/s at a 2,700 ft/min shortfall. A test of it was written
and flown both ways - the C172P, 737-300 and F-15C handed over at 3,000,
10,000 and 5,000 ft, each level and asked 1,000 ft below, level and asked to
descend at 1,000 ft/min, and pushed into a dive and asked to hold her
height - and the old seed never asked the nose more than 0.00 degrees the
wrong way in ten seconds, nor in dives of 6,000 ft/min. A test that cannot
be seen red on the old seed proves nothing, so it is not kept, and the dive
side is left as it was. Pitch asked, degrees past her pitch at the
hand-over over ten seconds, the wrong way at most / the right way at most
(linux-release):

| hand-over | seed | C172P | 737-300 | F-15C |
|---|---|---|---|---|
| level, a height 1,000 ft below | old | 0.00 / 3.35 | 0.00 / 2.21 | 0.00 / 1.24 |
| | path (this change) | 0.00 / 5.15 | 1.04 / 3.83 | 0.29 / 3.35 |
| level, a 1,000 ft/min descent asked | old | 0.00 / 4.80 | 0.00 / 3.12 | 0.00 / 1.77 |
| | path (this change) | 0.00 / 6.88 | 0.92 / 5.02 | 0.22 / 4.30 |
| diving 2,000 ft/min, her height asked | old (kept) | 0.00 / 13.41 | 0.00 / 10.69 | 0.00 / 9.39 |
| | path (not taken) | 0.00 / 13.80 | 0.00 / 12.45 | 0.00 / 11.26 |
| diving 6,000 ft/min, her height asked | old (kept) | 0.00 / 28.97 | 0.00 / 20.52 | 0.00 / 18.15 |

The path seed pushes a level hand-over over harder at first, and the
737-300's and F-15C's noses come back up to 1.04 and 0.29 degrees above
where they were handed over within the ten seconds - after the first three,
for the 737-300 - as the descent settles. **The B-2A**: 838 ft on the old
seed, 751 on the path seed. Seeded from the air instead of her inertial
climb, every row of this table and every lift-off figure below is the same
in all three builds (the C182 807 ft, was 808): in still air her angle of
attack is her pitch less her path.

**In an updraft** (`an_autopilot_handed_over_level_in_an_updraft_is_seeded_at_her_level_pitch`):
the C172P, 737-300 and F-15C, each started at her speed in still air and in
a steady 3 m/s updraft (591 ft/min over the ground) and asked to hold her
height, are seeded at 0.34, 2.50 and 2.10 degrees, their level pitch in
still air to the hundredth, in all three builds; the test allows a tenth
(3 m/s is 590.6 ft/min; JSBSim reads 591). Seen red on the seed as first
written, all three: the C172P seeded at -2.86 degrees against 0.34, the
737-300 at 1.34 against 2.50, the F-15C at 1.06 against 2.10 - at the
first review's one degree only the C172P was caught.

**The test** (`every_landplane_handed_over_at_lift_off_climbs_away_through_500_ft_and_never_touches_the_runway`)
now gives every landplane it flies a ceiling, at the worst of linux-debug,
linux-release and an x86-64-v2 release build plus a tenth of what that is
over 500 ft, and asserts 15 ceilings given, 15 flown and bounded. The three
builds agree to the foot:

| aircraft | before, ft at most | after | ceiling |
|---|---|---|---|
| 737-300 | 1,095 | 1,094 | 1,154 |
| 747-400 | 1,380 | 1,371 | 1,459 |
| 787-8 | 820 | 818 | 851 |
| A320 | 1,326 | 1,325 | 1,409 |
| A380 | 1,602 | 1,601 | 1,712 |
| **B-2A** | **838** | **751** | **777** |
| C172P | 678 | 678 | 697 |
| C182 | 808 | 808 | 840 |
| F-15C | 799 | 796 | 827 |
| F-22A | 1,104 | 1,033 | 1,087 |
| F-35B | 836 | 775 | 804 |
| Cub | 580 | 580 | 589 |
| Learjet 35A | 826 | 822 | 855 |
| Mosquito | 670 | 658 | 675 |
| PA-28 | 653 | 653 | 669 |

The airliners' heights are not overshoots: their take-off is over only once
the flap is up (sim::Departure), above 500 ft, and the hold keeps them
there; their ceilings bound that. The B-2A's remaining 251 ft is the pitch
rate on a 3,800 ft/min climb handed over already past its height, with no
lead - the lift-off climb-out does not level off with one (`level_off_at_end`
is set only for `to_ai_take_off`). Giving it one would change where every
airliner ends its take-off, and is not this item's.

**Verification.** The test green in linux-debug, linux-release and the
x86-64-v2 build, with the figures above. Seen red twice, each put back: the
B-2A's ceiling lowered to 740 ft ("b2 handed over at lift-off climbed to
750.981958 ft, over her ceiling of 740.000000"); and the seed itself put
back to the old one, which failed it three ways - the B-2A at 838.4 ft over
777, the F-22A at 1,103.5 over 1,087, the F-35B at 835.7 over 804.

**What else moved, and how near its bound** (the reviews of #483). 611
tests named for hand-overs, level-offs, the autopilot, take-offs, lift-offs,
climbs, stalls, dives, spirals, captures, holds, orbits, turns, gusts,
circuits, approaches and separation (`ctest -R`, the gust sweep left out)
were run in linux-release on the old seed and on the inertial one, printed
figures compared: 83 tests printed a different line (15 of them
multi-process tests, where lines move run to run). On the air seed, 614
passed: the 611, and three that the pattern, widened by `updraft`, also
picked up - the new updraft test and two thermal tests,
`allens_updrafts_have_the_size_and_speed_his_paper_gives` and
`each_thermal_in_its_prime_is_allens_updraft_and_between_them_the_air_sinks`; and the gust sweep, 589 tests,
passed once. The figures that moved toward a bound, the worst of
linux-release, linux-debug and x86-64-v2 (which agree to the hundredth but
for the Learjet's and Mosquito's reversals):

| test | figure | old seed | inertial seed | air seed | bound |
|---|---|---|---|---|---|
| the autopilot holds five classes' speeds in turbulence | C172P mean off | -0.98 kt | -1.07 | -0.99 | 1.078 |
| | A380 RMS | 3.84 kt | 3.96 | 3.88 | 4.03 |
| | 747-400 RMS | 3.77 kt | 3.83 | 3.84 | 3.96 |
| | Mosquito mean off | -1.18 kt | -1.21 | -1.23 | 1.34 |
| engaged in a descent, levels off within half a g | 737-300 g off 1 | 0.294 | 0.318 | 0.318 | 0.5 |
| the trim is never held for a stall | 737-300 pitch off on average | 3.80 deg | 3.60 | 3.40 | 4 |

**The speed-hold figures, and why the seed moves them at all.** That test
engages each aircraft on the step after `initialize`, in a gust of its
fixed turbulence seed that lifts every one of them 834 ft/min over the
ground - a gust, not a climb. With no climb asked, that is "less climb than
she has", so every one takes the new seed. The inertial seed took the gust
for a climb and seeded the C172P at -4.45 degrees, her pitch less a
4.3-degree gust angle: the C172P's mean went to -1.07 and the A380's RMS to
3.96, and the second review reset their bounds to 1.177 and 4.16. Seeded
from the air, they are -0.99 and 3.88: near main's -0.98 and 3.84, inside
main's bounds (1.1 x 0.98 = 1.078; 1.05 x 3.84 = 4.03), and those bounds are
put back. They still move a little because the seed is not the old one, and
the gusts then meet a slightly different flight. The resets of the second
review, and their red checks, are undone; the heavy-jets status file's
figures stand.

Everything else that moved moved by little or away from its bound: the
F-15C climbing past her envelope 1,040 -> 987 ft over (1,200), the circuit
lessons' hand-overs by seconds, the touch-and-go climb-outs a few feet
lower. The selftest hash is unchanged, `a94a3d8df2f6923b` in linux-release,
before and after.
