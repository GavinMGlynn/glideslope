# A gear let down on her belly: every retracting aeroplane (2026-11-30)

The item "A retracted gear let down while her airframe rests on the ground may
throw her to NaN" is ticked. The squat-switch hold (#448) kept the gear up in
nine of the eleven retracting aeroplanes; the F-35B (#455) and the Learjet
(#456) could not rest on their bellies at all and were left out by name.
With both landed on train #457, the wheels-up test's left-out list is empty.

**Verification:** `every_retracting_aeroplane_resting_on_her_belly_keeps_her_gear_up_with_the_lever_down_and_lowers_it_once_lifted_clear`
walks the 16-aircraft roster, counts 11 whose gear retracts and 5 without,
and holds all 11 - none left out - finite and on the ground with the lever
down, lowering the gear once lifted clear. It runs in train #457's full CI.
