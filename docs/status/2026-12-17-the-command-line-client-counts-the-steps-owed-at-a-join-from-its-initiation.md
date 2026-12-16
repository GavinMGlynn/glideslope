### The command-line client counts the steps owed at a join from its initiation, 2026-12-17

Phase 12a, "The command-line client's steps owed at a join, measured with
its initiation lost". Closed.

**What is still not true first.**
- **Asserted in the lost scene, one copy lost, and the plain join scene.**
  The braked and too-heavy scenes fly the same code; they were run green
  but assert no bound on it.
- **A session joined again** (net::Rejoin) still keeps no initiation time
  of its own: a stay after a rejoin counts as before, from its own start.
  A plan item is added for it (from the review).
- **No test holds that a take-over begun first owes nothing from the
  initiation.** The initiation is let go at a take-over, a hand-over and a
  take-back, and used only by the first prediction begun (from the review);
  but every command-line take-over scene begins its own aircraft first,
  which uses it up, so none would go red without that guard. Its take-over
  scene's figure read -1 step from the law's, 26 steps caught up.
- **Saturated `steps_into_input`** (65,535) counts nothing, as before.

**Why it read about 50 steps either way.** Two things, neither the lost
copy.
1. **The measure was against another step.** #553's review figure took the
   clocks' difference, first known, against her law's step *less the steps
   into her input* - where the server began counting. The window's, and
   the right one, is against her law's step itself: the prediction's step 0
   is her law's step, and flown on to now, an input sent now reaches the
   server her law's step plus the steps flown later. So the figure carried
   the steps into her input (some 25 to 30) on top of the real error.
2. **The count was from the stay's start, not the initiation.** The status
   of 2026-12-15 said the command-line client's steps are numbered by its
   session clock; they are not. `Predicting::advance` is fed the stay's own
   clock (`up_s`, from `stay`'s start), and a prediction begun on her law
   with no input applied flew the steps kept since the stay began less the
   steps into her input. The stay begins a round trip, the proof and her
   ground's making after the copy heard: that much short, whichever copy
   was heard. #553's change to the session clock moved nothing the
   prediction counts - hence 54 and 50.

**The change.** `stay` is given, at its first stay only, when the copy of
the initiation the server heard first was sent
(net::ClientSession::initiated_at); `Predicting::initiation_heard_before`
puts that on the stay's step clock (negative). Begun on a law told with no
input of its applied, `start` counts the steps owed as the window does -
`frontend::steps_owed_on_law` from that step, to at most
`sim::most_owed_at_a_join` - flying the newest kept and the rest before
them on what the server holds her on. Once, at the first prediction, and let go at a take-over, hand-over or
take-back. The
review figure now says "steps from the law's", as the window's line does,
and server_stovl_join.cmake's lost scene drops B's first initiation too,
asserts the session made on copy 1, and the figure within 12 steps; the
plain join scene asserts the same bound.

**Seen red** (Linux debug, no display, under the heavy lock):
- No initiation time given (the count from the stay's start, as before):
  **26 steps** from her law's; 46 steps caught up.
- Given the first copy's time (`first_initiated_at`), the one lost:
  **-30 steps**; 102 caught up.
Each was reverted.

**Green**: three runs, **1, 0 and 0 steps** from her law's; 77 steps caught
up; her pitch within 0.024 to 0.026 degree; about 120 s each. The plain
join scene, three runs: **0, 0 and 0**; after the review's guard, the
lost scene and the five command-line F-35B take-over and take-back scenes
green.

**Verification**: the lost scene red twice and green three times as above;
then the neighbouring tests listed in the pull request - every command-line
and windowed F-35B join scene, the session, rejoin and handshake tests,
and the compiles-clean-under-clang tests - green. The selftest hash does
not move: `selftest` does not connect.

**Cost.** None: the same scene, the same time.
