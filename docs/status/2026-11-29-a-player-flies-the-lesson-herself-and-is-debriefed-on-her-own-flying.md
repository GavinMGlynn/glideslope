### A player flies the lesson herself, and is debriefed on her own flying, 2026-11-29

The Phase 12c item "No player can fly a lesson herself": since #434 a
player chose any of the 42 lessons in the window client and the server's
instructor flew it and handed over, but the debrief she was shown was the
demonstration's and nothing judged her own flying after it. Now it does.

**What now works**

- **The instructor judges her own flying after the hand-over**
  (`sim::Instructor::attempt`): a second `LessonRun` of the same lesson,
  updated on every step once she has the controls, apart from the
  demonstration's (`run`). A lesson begun on the runway or on the approach
  - take-off, circuit, approach and landing - is put back where it began
  (the threshold, or two miles out on the glidepath, as it was when she
  asked for it) on the hand-over's step, while the instructor still has
  her, with her controller made afresh on the levers the lesson begins
  with (gear down, the approach's flap) - the server's lessons only
  (`put_back_for_her_turn`; the command line and the demonstration tests
  hand over where the demonstration ended), because the demonstration ended elsewhere (500 ft in the climb, or
  stopped on the runway); a lesson in the air is flown on from where the
  demonstration left her. From the hand-over nothing moves her but her own
  inputs. Her attempt is over when every stage is flown, or when it is
  stopped (`stop_the_attempt`): she stopped flying it (the stage she was on
  not judged), or she was wrecked (its needs judged as they stood,
  `LessonRun::ended`).
- **The server keeps the lesson after the hand-over** and tells her client
  each stage as she begins it and her own debrief at the end. Handed to the
  AI, asked for the learnt landing, a copilot's route sent, another
  aircraft taken over, another lesson asked for, or gone: her flying is
  debriefed on what she flew. Once handed over she is a person's aircraft
  like any (she gives way in the separation as a person does); only
  before it does the instructor "have" her.
- **Protocol 23 (`17`)**: `LESSON` gains two parts, `05` `FLYING` (her
  stage, below the count, no lines) and `06` `DEBRIEFED` (how many stages
  she flew, at most the count, and her debrief, 0 to 6 lines). TRANSPORT.md
  gives both byte for byte with what a reader refuses; THREATS.md says
  they add no surface. `ASK_LESSON` is unchanged.
- **The window client's lessons screen** has nine states now: `flying` -
  "You have control: fly it yourself", "Your stage N of M: NAME" and the
  stage's words - and `debriefed` - "Your flying: K of M stages flown" and
  her debrief, "Flown to the book" for all of it clean, "Stopped before the
  end" for fewer with nothing to say. The hand-over's line is now
  "The instructor flew N of M stages", and the screen keeps the
  demonstration's debrief apart from hers (`demonstration_debrief`).
- **A scripted player, for tests** (`--test-lesson-pilot well|badly|steady`,
  `frontend::LessonTestPilot`): after the hand-over the client's stick is
  worked out from her own prediction - ailerons to a bank, elevator on the
  climb rate through an integrating trim, throttle 0.7, gear down - and
  sent as her inputs, nothing else. `well` turns left at 30 degrees of bank
  through 65 degrees and rolls out; `badly` the same at 60 degrees; `steady`
  holds the wings level and the height, and hands her to the AI after
  `--test-lesson-pilot-for` seconds of her flight (20 by default).
  `--quit-once-lesson-over` with one quits once she is debriefed. Its gear
  lever is down from the start.
- **The hand-over is shown for five seconds** before her own first stage,
  which the server tells on the same step; her stages told meanwhile are
  then drawn one a frame, in order.
- **`--test-pace` holds until a lesson is handed over**: from then the
  server runs at real time, as her client predicts her.

**Verification**

- `after_the_hand_over_she_flies_the_lesson_herself_and_is_debriefed_on_her_own_flying`
  (unit, new): the C172P's turns lesson demonstrated through the
  instructor and then flown by the scripted player's hands - well, 3 of 3
  stages and nothing to do differently; badly, 3 of 3 and "Hold the bank
  steady through the turn", which the demonstration's debrief did not say;
  the take-off lesson handed over 0.0 m from the threshold, 4.7 ft up,
  0.2 kt, her attempt at its first stage, and ended part-way after 0 of 3
  with the stages she flew counted and the wreck said; and the Learjet's
  take-off, gear 0.00 at the demonstration's end, put back with it down and
  at least 1.00 in her first 3 s.
- `the_lessons_screen_shows_every_state_for_every_lesson_of_every_class`:
  nine states; every stage of all 42 lessons walked a second time as hers,
  her debrief with faults, none and stopped short, the demonstration's kept
  apart, and her first stage held behind the hand-over for five seconds.
- `every_refusal_the_document_names_for_a_lesson_is_refused`: the two new
  parts' refusals and edges (196 refusals, 15 edges); the version tests,
  the document's client and the gearstick refusal (`474c4453170401`)
  moved to 23.
- `every_state_of_the_lessons_screen_is_drawn_and_reads_back_off_its_frame`:
  nine states shot and read back off their frames, 9 of 9 - handed over
  ("The instructor flew 3 of 3 stages"), flying ("Your stage 1 of 3"), and
  her own debrief ("Your flying: 3 of 3 stages flown", flown to the book),
  with the client told `flying` stages 1 to 3 and `debriefed, 3 of 3`.
- `every_lesson_from_N_by_sevens_is_demonstrated_in_the_window_client_then_flown_by_her_and_debriefed_on_her_own_flying`,
  seven pieces, 42 of 42: every lesson demonstrated, handed over, then her
  first stage told, her own debrief told, drawn and read back, and every
  stage told as hers below the count. The light aeroplane's turns flown well:
  3 of 3, nothing to do differently. The airliner's turns flown badly: 3 of
  3, "Hold the bank steady through the turn", which its demonstration's
  debrief ("flown to the book") did not say. The other 40, a steady hand for
  20 s and then handed to the AI: 0 stages flown of each (wings level and
  height held finish no stage of any lesson), with the faults it flew into
  named - "Hold the climbing speed", "Hold the approach speed", "Hold the
  height as the speed comes back", "Keep her straight on the take-off
  roll"; none wrecked. On linux-debug, four at once, the pieces took 277
  to 360 s each.
- **The full linux-debug suite** (`-LE "timing|nightly|gust_sweep"`, 1699
  tests) on the commit before the last fixes: 4 failed, each since fixed and
  run again green with every instructor, lesson, protocol and message test:
  three instructor tests that watch her after the hand-over, which the
  put-back moved (it is the server's now, `put_back_for_her_turn`), and the
  gearstick refusal's version byte.
- **Seen to fail**, each reverted: her flying not judged - `flown well, all
  three stages and nothing to do differently` (0 of 3); not put back -
  `handed over on the threshold, stopped` (2,379 m out, 500 ft up); the
  stages counted after a wreck's judging - `ended part-way, her attempt is
  over with the stages she flew`; the AI's levers carried into the put-back
  - `put back on the threshold, her gear stays down` (0.83); her debrief
  sent as the demonstration's - `airliner-turns: flown badly, she was
  debriefed 3 of 3 stages flown: '' (the demonstration's: 'flown to the
  book')`; no `FLYING` told - `airliner-approach-and-landing: the client was
  never told she flies stage 1 of 3 herself`. And before their fixes, by
  the tests themselves: the hand-over never drawn (told on one step with
  her first stage), her first stage never drawn (released all at once),
  the hand-over's line wrapped at 480 pixels, and a wreck at the put-back
  debriefed "8 of 8 stages flown, flown to the book". (A reader taking a
  part of 7 was not caught: the part's switch refuses it anyway, as with 5
  before, so that break was no break.)

**Decisions**

- **Put back where the lesson begins, at the hand-over.** A take-off
  cannot be flown from 500 ft, nor an approach from a stop on the runway;
  the lesson she asked for begins where it begins (the 2026-11-28 decision,
  "she is moved because her person asked"), and the move is made on the
  hand-over's step while the instructor still has her - before her client
  predicts her. During her own flying the server never moves her.
- **Stopping is not failing.** A lesson she stops flying is debriefed on
  the stages she flew; the stage she was on is not judged (its needs had
  not come due), as `LessonRun` already treats an abandoned lesson.

**From the review of #440**

- **A put-back that fails ends the lesson; the server goes on.** Putting
  her back is a start, and a start can fail - a trim in live wind, JSBSim
  refusing the conditions - which threw out of the server's step. The
  server catches it, ends the lesson ("her own turn could not begin: ..."),
  tells her client (`ENDED`, TRANSPORT.md) and goes on.
  `a_lesson_whose_put_back_for_her_turn_fails_ends_told_to_her_and_the_server_goes_on`
  (new, port 24939, a long `--timeout 30` counted: 80 and 68) makes it fail
  (`--test-put-back-fails`) at a Cessna's take-off hand-over and holds the
  client to the reason and the server to exiting 0. Seen red with the catch
  taken out: the server stopped at the hand-over, and the client, waiting
  on it, ran into ctest's 900 s.
- **A wreck is said within the six lines** (`net::debrief_ending_with`):
  the faults before it are cut, not it. Held after 2, 5, 6 and 7 faults in
  `every_refusal_the_document_names_for_a_lesson_is_refused`; seen red
  without the cut ("after 6 faults the wreck is still said, last").
- **The approach and circuit put-backs are asserted**: the C172P's approach
  handed over 3,688 m out, 688 ft up, at 59.8 kt with flap 1.00 of its
  1.00, at its first stage; its circuit on the threshold, stopped, at its
  first stage. Each seen red with its put-back taken out.
- **The well and badly flights are asserted by name**: each piece checks
  both lessons are in the list before it flies, and that the piece holding
  either flew it so. Seen red with `light-aircraft-turns` misnamed.
- **A squat switch keeps her gear down on the ground** (the tail, fixed):
  every retracting aircraft's file says `squat-switch`, with its source -
  for most a squat (weight-on-wheels) switch, which disables retraction
  with weight on the gear even with the lever up; for the Mosquito,
  geometric locks the load holds (docs/ASSETS.md). `sim::Aircraft` holds
  her gear where it is while any wheel bears weight. **And, this project's
  choice, for 120 steps after a start standing on the ground** whether or
  not a wheel bears weight: the Mosquito's model lifts a wheel for a step
  as she settles, and her gear began to come up (0.993) - which a real
  switch, closed by her standing weight, would not allow. A restore is no
  start. (A first version held it below 40 kt instead, as an airspeed
  switch might: no source gives such a speed, and it would have stopped an
  F-35B hovering after a vertical take-off from raising her gear.)
  `every_aircraft_whose_gear_retracts_keeps_it_down_on_the_ground_with_its_lever_up`
  (new): all 11 retracting aircraft stood with the lever up for 5 s, gear
  1.000; each then brings it up in the air. Seen red with the switch taken
  out (737-300's gear to 0.000), and red without the settling hold
  (mosquito-fb6's to 0.993).
- **The selftest's hash did not move**: its C172P has fixed gear, which the
  squat switch never touches (it acts only where her model's gear
  retracts), and the instructor's changes are not flown by it.
- **The full linux-debug suite again** (1,701 tests) after the round: 3
  failed, each fixed and run again green - the new test's port was another's
  (now 24939), the server's usage test did not know `--test-put-back-fails`,
  and the nightly's repeat of the multi-process tests, dealt into nine
  shards, put each past 90 of its 120 minutes with her own flying of every
  lesson: it has ten now (`.github/workflows/nightly.yml`). The seven
  pieces took 284 to 347 s each, none wrecked; the light aeroplane's turns 3
  of 3 flown to the book, the airliner's 3 of 3 with the bank named.

**Tails**

- **An unexplained JSBSim table assertion is reachable on the server's
  put-back.** Put back on the threshold on the demonstration tests' flat
  ground, with the AI's levers carried in (before her controller was made
  afresh), the Learjet's take-off failed `FGTable::GetValue`'s assertion
  (factor outside 0 to 1). The server's put-back is the same code; it has
  not been seen there, nor since the fix, but its cause is not found.
