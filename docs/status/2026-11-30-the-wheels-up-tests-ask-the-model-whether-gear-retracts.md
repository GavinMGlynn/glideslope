### The wheels-up tests ask the model whether her gear retracts, 2026-11-30

**What was wrong.** `test_wheels_up.cpp` and `test_crash.cpp` each decided
"does the gear retract" by searching the model's XML for the exact text
`<retractable>1</retractable>`. The Mosquito's model writes
`<retractable> 1 </retractable>`, so she was counted with the fixed-gear
aeroplanes and her belly landing was judged as theirs.

**Seen red first.** With the counts changed to eleven retracting and four
fixed and the old text match left in, both tests failed:
`eleven aircraft raise their wheels, not 10` (test_wheels_up.cpp:243) and
`eleven retract and four do not, not 10 and 5` (test_crash.cpp:189). The
slide table printed `mosquito-fb6 down ... [wheels do not retract]`.

**The fix.** Both tests drop their file-reading copy and ask the loaded
model through `Aircraft::gear_retracts()` (any contact's retractable flag, as
JSBSim parsed it). The walks state their space: sixteen aircraft, one flying
boat left out, eleven that retract, four that do not (C172P, C182, Cub,
Cherokee).

**Verification.** `every_aircraft_put_down_with_its_wheels_up_rests_on_its_airframe`,
`an_aircraft_that_comes_down_on_its_airframe_is_wrecked` and
`every_retracting_aeroplane_resting_on_her_belly_...` pass on linux-debug,
the Mosquito included: she comes to rest on her airframe within the stated
friction's factor of three, and is wrecked on a belly drop. No simulation code
changed; the selftest hash is untouched.
