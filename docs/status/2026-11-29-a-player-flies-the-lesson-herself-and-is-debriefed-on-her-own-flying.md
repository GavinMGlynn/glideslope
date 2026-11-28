### A player flies the lesson herself, and is debriefed on her own flying, 2026-11-29 — open: not yet verified end to end

**Still open: the window-client tests of it have not been seen green.**
The code is in and its unit tests pass; the every-lesson pieces and the
lessons-screen test, changed to fly her own attempt, have not been run to
the end since the last fix, and no deliberate break has been seen red yet.
The item stays `[ ]` until they are.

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
  her, because the demonstration ended elsewhere (500 ft in the climb, or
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
  "Demonstration debrief: N of M stages flown", and the screen keeps the
  demonstration's debrief apart from hers (`demonstration_debrief`).
- **A scripted player, for tests** (`--test-lesson-pilot well|badly|steady`,
  `frontend::LessonTestPilot`): after the hand-over the client's stick is
  worked out from her own prediction - ailerons to a bank, elevator on the
  climb rate through an integrating trim, throttle 0.7, gear down - and
  sent as her inputs, nothing else. `well` turns left at 30 degrees of bank
  through 65 degrees and rolls out; `badly` the same at 60 degrees; `steady`
  holds the wings level and the height, and hands her to the AI after
  `--test-lesson-pilot-for` seconds of her flight (20 by default).
  `--quit-once-lesson-over` with one quits once she is debriefed.
- **`--test-pace` holds until a lesson is handed over**: from then the
  server runs at real time, as her client predicts her.

**Verification**

- `after_the_hand_over_she_flies_the_lesson_herself_and_is_debriefed_on_her_own_flying`
  (unit, new): the C172P's turns lesson demonstrated through the
  instructor and then flown by the scripted player's hands - well, 3 of 3
  stages and nothing to do differently; badly, 3 of 3 and "Hold the bank
  steady through the turn", which the demonstration's debrief did not say -
  and the take-off lesson handed over 0.0 m from the threshold, 4.7 ft up,
  0.2 kt, her attempt at its first stage, and stopped after 0 of 3 with
  the stages she flew counted. Passed on linux-debug. Not yet seen red.
- `the_lessons_screen_shows_every_state_for_every_lesson_of_every_class`:
  nine states now; every stage of all 42 lessons walked a second time as
  hers, her debrief with faults, none and stopped short, the
  demonstration's kept apart. Passed; its check that the hand-over is held
  five seconds before her first stage was added with that fix and **has
  not been built or run yet**.
- `every_refusal_the_document_names_for_a_lesson_is_refused`: the two new
  parts' refusals and edges (196 refusals, 15 edges), and the version tests
  moved to 23. Passed.
- `every_state_of_the_lessons_screen_is_drawn_and_reads_back_off_its_frame`
  (now nine states, `--test-lesson-pilot well`): its first run showed the
  whole path working - the client told `flying` stage 1, 2 and 3 of 3 and
  `debriefed, 3 of 3 stages flown`, the screen drawn flying and debriefed,
  flown to the book - but never drew the hand-over, which the server tells
  on the same step as her first stage. Fixed (the hand-over shown five
  seconds first); **not yet run again**.
- **Not yet run**: the seven every-lesson pieces (her own flying of all
  42, steady for 40, the light aeroplane's turns well and the airliner's
  badly), the full linux-debug suite, and the Windows build. The machine's
  heavy lock was held by other agents' suites for most of the afternoon.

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
