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

To be filled in from the runs.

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
