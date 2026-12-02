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

**What changed.** `src/sim/autopilot.cpp`: handed over climbing faster than
the climb asked, the integral is seeded at the pitch that climb wants - her
pitch with her flight path (asin of climb over true airspeed) taken off and
the asked climb's path put on, the attitude at the angle of attack she has.
Everything else is seeded as before, so a dive, a level hand-over and an
eased climb (the climb asked equal to hers) start as they did. The command
still walks from her pitch at the pitch rate; nothing steps. It is general,
not the B-2A's: every hand-over to the autopilot climbing faster than asked
- every take-off's level-off at its lead included - starts from it.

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
x86-64-v2 build, with the figures above. The B-2A's ceiling lowered to 740
ft, the test went red ("b2 handed over at lift-off climbed to 750.981958 ft,
over her ceiling of 740.000000"), and was put back. The tests named for
hand-overs, level-offs, the autopilot, take-offs, lift-offs, climbs, stalls,
dives, spirals and captures (336, `ctest -R`) passed in linux-release but for
19 that need the server or the client, not built here, which CI runs. The
selftest hash is unchanged, `a94a3d8df2f6923b` in linux-release, before and
after.
