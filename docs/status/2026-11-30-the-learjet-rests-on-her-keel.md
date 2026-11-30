### The Learjet rests on her keel, 2026-11-30

**What was wrong.** With her wheels up, the Learjet 35A's model could touch
the ground only with her tip tanks (FS 385.6) and her ventral fin. Her centre
of gravity's limits, FS 366.31 to 387.00, lie ahead of the tanks, so she
settled, tipped slowly onto her nose and went over onto her back. Seen red
first: with her name taken off the left-out list of
`every_retracting_aeroplane_resting_on_her_belly_keeps_her_gear_up_with_the_lever_down_and_lowers_it_once_lifted_clear`,
she "stopped" at 1.18 ft for two seconds, then moved at 2.70 kt and ended
180 degrees over, and the test failed.

**The fix** (`tools/make_learjet35a.py`, `KEEL`). Four scraping airframe
contacts on her centreline, at the stations of her maintenance manual's
Fuselage Structural Station Diagram (MM 6-00-02 figure 1; the intaerotechamt
copy, SHA-256 `3ae55c96...`, already pinned in `docs/ASSETS.md`):
- frame 9, FS 221.59, and frame 15, FS 355.49, both at WL 0. The manual's
  sheet 2 puts the fuselage's bottom at WL 0 "typical frame 9 to frame 15".
  MM 6-00-03 puts the keel beam under the wing at WL 0 at its forward end,
  FS 346.63.
- frame 1, FS 107.38, WL 4.5: the nose, ahead of its wheel well.
- frame 22, FS 411.85, WL 2.2: the keel under the wing, rising toward the
  aft pressure bulkhead.

Rechecked against MM 6-00-03, which starts the Aft Keel Beam at FS 421.42,
WL 7.58: that beam is inside the fuselage, not its skin. Read again at FS 418
to 440, the diagram's outer skin line runs unbroken through the bulkhead, at
WL 2.3 at FS 418, about 3.0 at FS 423 and 4.1 at FS 430. It rises parallel
to the beam (0.13 against the beam's 0.14 in per in), about 5 in below it. So
frame 22 stays at WL 2.2.

The last two are measured off the diagram at 300 dpi. Its stations are
scaled from her nose (FS 86.75) to her aft pressure bulkhead (FS 421.42),
4.385 px/in. Its heights are scaled by the fuselage's 63 in depth
(4.277 px/in), from the WL 0 line drawn at frames 9 and 15. Her centre of
gravity lies between frames 15 and 22 at every loading the AFM allows, so she
rests on them nearly level, and leans onto one tip tank 7 in above her belly.
Each contact takes `tools/ground.py`'s scraping friction, 0.4, and its
stiffness. At 18,300 lb that is a spring that sinks a quarter of a foot under
her whole weight on one point, 73,200 lb/ft, damped critically at
12,905 lb/ft/s. No published guide sizes a JSBSim airframe contact; the
FlightGear wiki's "JSBSim GroundReactions" gives the spring as weight over
deflection.

**Upright is asserted now, not only implied.** The belly test also fails an
aeroplane whose roll or pitch passes 30 degrees at rest or with her lever
down. It was seen red on the old model: "rolled or pitched 180 degrees: not
upright on her belly". The aeroplanes held to the test are now counted
from those that came to rest. The count must equal those not left out by
name, so a rest that breaks fails the count. Seen red by making one
aeroplane never rest, then reverted.

**Verification.** In `linux-debug`, with the new model, she rests 1.98 ft up
(centre of gravity above the runway), tilted 2.5 degrees at most, moving
0.02 kt with her lever down. Lifted clear, her gear comes to 1.0. The F-35B
is the only name left out. Slid in gear-up from 150 kt she stops in 928 m.
The test's own figure for a slide at its scraping friction of 0.4 is 759 m,
and it allows up to three times that. Also green with the new
model: the wheels-up rest, the drop, the comes-down-on-airframe and
landplane-on-water wreck tests; her lesson demonstration and put-backs
(`the_learjet35a_is_demonstrated_every_lesson_of_her_class_and_handed_over`,
`an_aircraft_put_back_to_an_earlier_snapshot_flies_on_as_a_fresh_restore_does`,
the client put-back pair); the flare, rotation and take-off field length
tests; the B-2/Learjet hand-over climb-away; and
`the_committed_learjet_35a_is_what_its_script_writes`.
