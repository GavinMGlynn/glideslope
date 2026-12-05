# A loading told mid-flight loses nothing (2026-12-06)

**The item** (Phase 12c, from the review of #514): `client::Flight::load`,
a loading of another name told by the server, begins her prediction again
from her motion, as `Flight::put_tanks` did before #514 - which lost the
steps flown on since a take-over, a 17 to 26 m first correction.

**Closed on figures, with no change.** Where a loading of another name can
reach a flight that is predicting:

- **A take-over** builds her flight anew at the loading the aircraft taken
  over carries, before her prediction begins: `client_loading`'s TAKE_OVER
  case (linux-release) prints both take-overs' flights beginning at their
  loadings and no "the server loads her at" line; its first corrections
  after were 2.73 m and 0.000006 m, neither near a load.
- **A lesson** is the one place: the server loads her as the lesson begins
  (`Instructor`'s loadings for the approach, the take-off or as her
  figures were measured), at the same moment it puts her at the lesson's
  start and its AI takes her. In `every_lesson_from_1_by_sevens`
  (linux-release, 280 s, passed) each of the six lessons told a loading of
  another name told it once, the line before it "asked the server for the
  lesson ...", with 0 lb burned: the steps flown before were flown where
  she no longer is, and nothing of them is hers to keep.
  `client_every_lesson.cmake` already holds that she is loaded once, as
  the lesson begins, and not again.

So routing a loading through the prediction (`Prediction::put_tanks` for
its tanks, the aircraft for its pointmasses) would change nothing a
player sees. Not made: no test could be seen red on it.

**Not touched:** the F-35B's first take-over in `client_loading` is put
right by 2.73 m at its first word - her model's own loading, flown by the
AI; not this item's (no loading told there). Noted here; it is not judged
by that test.
