### The S.23's demonstrated alighting never wrecks her, 2026-12-18

Phase 5c, "A flying boat is taught on water whose approach and departure
are clear". Closed.

**What failed.** CI run 50228558476 (Ubuntu linux-debug, shard 12 of 15)
failed `every_forty_second_lesson_from_32_...`: the server's instructor
wrecked the S.23 in the seaplane circuit's last stage, "struck the ground
with its airframe", while no client input reached her. Main had passed the
same test on 3ac0bb4c.

**Why it was intermittent.** A flying boat's lesson begins where she is when
her client asks for it (the server's `lesson_runway`), and she has been
flying north from the plan's start off Bondi at 100 kt since she joined, so
where that is depends on how long the client took to ask. The lane was the
first way from north, by ten degrees, along which the next 3,000 m was all
water; **nothing looked behind her**. Asked off South Head, the first ways
north run into the Heads and the lane chosen was "water 30", whose approach
from the south-west is over the Vaucluse ridge. The circuit raised its own
height for that ground, but its final is a three-degree glidepath to the
water, and it flew into the ridge.

**Reproduced** with a scratch command that teaches the lesson over the
collision DEM from a given place, the lane picked as the server picked it,
judged by `sim::GroundJudge`: asked every 0.002 degrees of latitude along
her track from -33.904 to -33.842 at 151.290, the lanes were "water 0"
and handed over 8 of 8 from -33.904 to -33.848, and "water 30" and
wrecked from -33.846 to -33.842 - 1,221 to 1,237 m short of the threshold
(920 m at -33.842), 14 ft over ground 250 ft above the water, level and
at 86 kt on the path. The CI log's "water 30, heading 30" is the same lane.

**The fix.** `sim::water_lane` (sim/instructor.hpp) is the server's choice
now, and looks past the water: a lane is taken only if no ground, along its
3,000 m or out to eight miles past either end, on its line and 100 m either
side, rises above a surface climbing at 20:1 from the water at its ends.
20:1 is a visual runway's approach surface (14 CFR 77.19(d)) and the
steepest approach ACRP Report 78 calls safe for a seaplane base, citing
FAA AC 150/5395-1A; the FAA Seaplane Handbook and the base AC prefer an
approach over water, which a lane clear of the ground allows without
asking for it. Where water lies under her but no lane is clear, the lesson
is refused and says so.

**Measured, the same 35 places over the DEM** (-33.904 to -33.836 by
0.002, at 151.290): every one handed over 8 of 8, none wrecked. Lanes
"water 0" from -33.904 to -33.858; "water 20" from -33.856 to -33.850,
whose old "water 0" had passed; and off the Heads, where the old lane
wrecked her, "water 140", "120", "90", "60", "50", "40" and "40" from
-33.848 to -33.836. Her touchdown 855 to 961 m past the threshold and
within 5 m of the line throughout. **Not measured**: places off any
coast but this one, and the lanes' 100 m sides are the lane's line moved
sideways, not the approach surface's widening.

**Verification.**
- `a_flying_boat_is_never_taught_on_water_whose_approach_or_departure_rises_above_twenty_to_one`
  (unit): open sea gives the first way, north; then for every way a lane
  can point, 36, and both its ends, a hill 100 m tall on its approach (600
  to 2,000 m behind her) or its departure (600 to 1,600 m past the lane's
  end), and the lane chosen is never that way; a hill 20 m tall, under the
  surface, on the first way's approach or departure leaves it chosen. The
  72 cases walked are asserted against 36 ways times 2 ends. **Seen red**:
  with the surface check taken out, it fails at its first case, "a hill
  above 20:1 on her approach keeps her off the lane pointing 0".
- `the_s23_circuit_from_water_with_high_ground_behind_its_first_lane_is_not_wrecked`
  (unit): the S.23 taught the seaplane circuit on water with a hill 100 m
  tall behind the first lane, as off South Head, judged by
  `sim::GroundJudge` from her first step: taught on "water 40" and handed
  over 8 of 8, 43 s on a local linux-debug. **Seen red**: with the surface
  check taken out she is taught on "water 0" and "struck the ground with
  its airframe, 7 of 8 stages flown" - CI's wreck, in its last stage.
