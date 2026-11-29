### A gear let down on her belly is held up, 2026-11-30

**What was wrong.** #446 left a tail. A retracting aeroplane resting on her
airframe, gear up, with her lever put down, let her gear down into the
ground. The squat switch (#440) holds a gear down while a wheel bears weight.
It also took her belly's weight as "weight", and its rule only ever moves the
gear down, so it let the gear down too. JSBSim counts a retractable wheel only
once it is out (FGLGear, position above 0.99), and then at its full length.
The wheels came back feet below the runway with their springs' whole force.
That is the mechanism that threw the Learjet's put-back to NaN.

**Reproduced first, before the fix.** In the new test, each aeroplane is set
down still, level, gear up and engines off, with her lowest airframe point
half a foot above flat ground. She is left to settle until she has been still
on her airframe for two seconds (under 0.5 ft/s along the ground and up or
down; her contacts are springs, and some rock on them for a while). Then her
lever goes down and she is flown for a minute. Every one that rests had her
gear come down to 1.0 and was lifted off her belly: the 737-300 by 6.0 ft, the
747-400 7.6, the 787-8 32.9 (and moved 1.6 kt), the A320 11.0, the A380 9.0,
the B-2A 3.5, the F-15C 3.2, the F-22A 3.7, the Mosquito 2.2. None went to
NaN on flat ground, standing still. The put-back's NaN needed her moving.

**The fix** (`sim/aircraft.cpp`, `Aircraft::set_controls`). A real gear
cannot come down through the ground, and its actuator cannot lift the
aeroplane onto it. One landed on her belly is lifted on jacks or air bags
before her gear is lowered. So while any part of her but a wheel touches
(`contact().airframe`) and the gear is not fully down, the gear command is
held at the gear's position. It follows the lever again once she is off.
This applies to every retracting aeroplane, after the squat switch. With the
gear already down it changes nothing.

**Verification.**
- `every_retracting_aeroplane_resting_on_her_belly_keeps_her_gear_up_with_the_lever_down_and_lowers_it_once_lifted_clear`
  (`tests/unit/test_wheels_up.cpp`). With the fix, all nine that rest keep
  their gear at 0.000, rise at most 0.01 ft and move at most 0.34 kt (the
  747-400 rocking). Then she is lifted clear: started again 3,000 ft up at
  her catalogue airspeed, her gear where her belly left it (a test's
  placing; nothing in the product moves her). With the lever still down,
  her gear must come all the way to 1.0 within the minute.
- **What the test pins, and what it does not.** It was seen red for her
  gear coming down on her belly and lifting her off it, not for a NaN. On
  flat ground, standing still, none of the nine went to NaN without the
  fix. So the test is named for staying on the ground with her gear up.
  Her state staying finite is checked too, on the side. That is not
  evidence about the put-back's NaN, which needed her moving.
- **Seen red, twice.** Each was a temporary deliberate bug, reverted after:
  - The fix's one assignment removed: the test failed for all nine, as
    above.
  - The hold kept without its contact condition, so a gear stopped on her
    belly stays up for good: all nine failed "lifted clear, her gear came
    only to 0.000000". Reverted, it passes, and every one of the nine
    lowers her gear to 1.000 once lifted.
- **Coverage asserted.** All 16 aircraft are walked: 11 retract and 5 have
  no gear to lower (C172P, C182, Cub and Cherokee on fixed wheels, the S.23
  on none). Of the 11, nine are held to the check and two are left out by
  name, with their reasons in the test. A name on that list that starts
  resting fails the test as stale:
  - The **F-35B**: set down still, she rolls onto her off-centre belly point
    (BELLY_2, y = -12.8 in) and a wing tip. Her airframe contacts give a
    force of a million pounds in one step and throw her 150 ft up, tumbling,
    with her gear up throughout. She never comes to rest. This is her
    model's contacts, not her gear. New plan item.
  - The **Learjet 35A**: her only airframe contacts are her two tip tanks
    and her ventral fin. Resting on them she tips slowly onto her nose and
    over onto her back. Her gear stays held at 0 the whole time. New plan
    item.
- Run on this branch in linux-debug: 49 tests match wheels, airframe,
  wrecked, gear, squat, belly, demonstrates, hands_it_over and put_back. All
  44 that are in the unit-test binary passed, including the take-off,
  approach and circuit demonstrations with their put-backs. The other 5
  need the server binary, which was not built locally (the machine's heavy
  lock was held by a suite running for hours). They are left to CI.
- **Its CI cost.** The first full run (46276851488) failed only on macOS
  debug's night's-way shard sizing: the new test was unmeasured and counted
  at 60 s, which put one shard a hair over 75% of its 45 minutes (printed
  33.7). Its measured times on that run were 1.3 to 1.5 s on the release
  runners, 3.0 on windows-clang, 11.1 on windows-debug and 19.8 on
  linux-debug. It is now given `COST 2`, which counts 24 s on a debug
  preset, until a night's run measures it on macOS. That did not move the
  shards (run 46287359017: all nine still at 33.7). macOS debug's table
  lacks 110 tests, each counted at 60 s, and main was already on the edge.
  So macOS debug's tests go from nine shards to ten (ci.yml), about 30.3
  minutes each. The ten jobs queue on macOS's five runners as the nine
  did. Measuring the table again is a plan item of its own.
- The selftest hash does not move. The selftest flies the C172P, whose gear
  does not retract, and the new code is inside `retractable_gear`.

**Why the plan item stays open.** Its verification is "every retracting
aeroplane", and two of them cannot be landed gear-up and stopped until
their contacts are fixed.

**Searched.** "JSBSim retractable gear extended while on ground structure
contact explodes NaN": the FlightGear wiki's JSBSim GroundReactions page
confirms that a gear at 99% extension or less is ignored as retracted, and
that BOGEY contacts are unstable at steep angles. JSBSim discussion #819
covers NaNs from impacts. None reports this case. "after gear-up landing
lowering landing gear on the ground actuator cannot lift aircraft weight
jacks airbags recovery": the recovery literature (Flying magazine's "Gear-Up
On Purpose", AMS Aircraft Recovery, FAA aircraft-removal guidance) has a
belly-landed aeroplane lifted on jacks or air bags before her gear is
lowered.

**Tails found, not fixed here.**
- The existing `every_aircraft_put_down_with_its_wheels_up_rests_on_its_airframe`
  passes the F-35B as "came to rest" on a moment under 1 ft/s. Put down
  there, she flies off and tumbles. Its `wheels_retract` also counts the
  Mosquito as fixed-gear: her model writes `<retractable> 1 </retractable>`
  with spaces, and the search is for the unspaced form. The first is named
  in the F-35B's plan item. The second is a plan item of its own.
