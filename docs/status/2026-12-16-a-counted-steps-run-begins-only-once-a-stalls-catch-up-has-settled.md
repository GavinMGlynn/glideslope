### A counted steps run begins only once a stall's catch-up has settled, 2026-12-16

Phase 12a, "A counted steps run began before a stall's catch-up had
settled". Closed.

**What is still not true first.**
- **The four steps rest on one night's replay**: the samples of nightly
  49522563588's two runs at 100 and 200 ms, replayed. No other run was
  replayed.
- **The floor's figures are the same**: a quarter, and 200 words of
  settling, come from the unit test's built flights and this machine's runs.
  No CI run has said its steps left out yet.
- **A pace wrong only part of the time** is held only by the floor's
  quarter. A client 3% off for less than a quarter of the flight, beyond
  the settling, and right for the rest would pass. The steps it did count
  would be right.
- **The nightly's failing run, with the fix, is estimated, not run.**
  Replayed, its steps left out fall inside the 200 words after stall 2's
  window and after the take-back. So it would pass the floor.
- **The words of a stall's window are still left out**, as before. A run
  begins at the first word that is past the stall's 60 words and settled. It
  no longer begins at the 60th word on its own.
- **Dropped from the first version of this file**: "its metre checks still
  fail such a client". That was never shown. The floor now refuses such a
  client.

**What was wrong.** The command-line client counts its own steps and the
server's from the first update compared to the last, in runs, and sums them
("paced in steps"). A word compared is placed at the server's step less the
clocks' difference it was flown under. So between two words, this client's
steps less the server's are minus the move in that difference. A run ended
at a machine's stall and began again at the first word after the stall's
catching-up words and the 60 after them (frontend::MachineStalls). On a
starved macOS runner the server was still catching up after those 60 words:
the samples climbed to 398 and fell back, and the held difference went
357, 382, 368 across the run counted. The client said "570 flown here while
the server flew 590", outside the check's 590/100 + 2 = 7.

**The change.** `frontend::StepsCounted` (src/frontend/steps_counted.hpp)
now does the counting that glideslope_cli did inline.
- A run ends at a machine's stall, at a prediction begun again, and at any
  word whose clocks' difference has not settled. The next run begins at the
  first settled word outside a stall's window.
- The line says the server's steps it left out, and how many of them fell in
  the 200 words after a stall's window or a prediction begun.
- **The floor**, in both server_impaired.cmake and
  server_paced_prediction.cmake (from the review of #552). Leave out the
  steps within those 200 words. Of all the server's steps, counted and left
  out, at most a quarter may be left out beyond them, and some must be
  counted.
- **Why the settling is apart.** The nightly's run was still settling about
  140 words after its stall's window. The pace loop's time constant is 2 s
  and the window is 2 s, so 200 words is the window plus three time
  constants.
- **Why the floor is not 15%.** Counted against the floor, the built
  catch-ups would leave 30% to 42% out. A floor of 15%, or even a quarter,
  would refuse the very catch-up this item forgives.
- **Why a quarter.** A built 40-step jump with no stall leaves 11% out. The
  most seen on a run here is 187 of 2,868 (7%). A client 3% slow throughout
  leaves 39% out, and only the floor refuses it.
- The check's allowance is unchanged.

**The settle criterion**, and why. The prediction must know its difference
(sim::offset_settled words). The least of the window's newest ten samples
(sim::pace_window) must be within four steps of the held difference, and so
must the least of its oldest ten.
- **Climbing** (a server still catching up): the held difference is the
  least of the window, so it lags the climb across the window, and the
  newest samples show that.
- **Falling**: the held difference is lowered once ten samples are below
  it, so it follows them closely. But the oldest samples stand above it by
  the fall, and they show that.
- **Steady**, through 60 ms of jitter: the samples scatter over about ten
  steps, and the least of ten is within two or three of the least of fifty.
- **Replayed** over that night's samples (both runs, 100 and 200 ms), four
  steps broke the steady runs less often than three. Every failing run
  summed within 2 steps. The catch-up's climb, 20 steps and more across a
  window, was never inside four.
- A jump, with no stall, is caught the same way.

**Verification.**
- `a_counted_steps_run_begins_only_once_a_stalls_catch_up_has_settled`
  (tests/unit/test_machine_stalls.cpp) builds its flights through the real
  MachineStalls, sim::ClockDifference and StepsCounted.
- **The scatter** is the samples heard on the nightly's take-back, 0 to 10
  steps, cycled.
- **The flights**, each 400 words long:
  - each event (a stall, a jump of 40 steps, a prediction begun again) with
    the difference climbing 40 steps after it, and with it falling 40;
  - a steady flight;
  - a client 3% fast throughout, and one 3% slow;
  - the steady flight settled within no step at all.
- **What must hold.** The events and the steady flight must pass the
  allowance and the floor. The steady flight must be counted all but its
  first 24 words and a step in fifty. The drifts must be refused, and so
  must the steady flight within no step.
- **Coverage.** The test counts the flights it judged against the space,
  events by moves plus the four others: 10 of 10. Left out, and named in
  the test: a move with no event. That is a pace wrong for a while, which
  is the drifts' case.
- **Green**, here steps to the server's (left out, settling):
  - stall climbing 1083 to 1087 (473, 463); falling 1141 to 1140;
  - jump 1546 to 1546 (331, 125), both ways;
  - begun again 1083 to 1087 and 1141 to 1140;
  - steady 1735 to 1734 (143, 125);
  - 3% fast 1045 to 1024: refused by the allowance;
  - 3% slow 459 to 465 with 1406 left out: refused by the floor alone;
  - within no step: 77 to 77, 1814 left out: refused.
- **Seen to fail** with every word taken as settled once the difference is
  known (the count as it was):
  - all six events were refused, for example the climb after a stall at
    1553 to 1584 with 17 allowed;
  - the steady flight within no step passed, 1849 to 1848.
- **Seen to fail** without the floor: the 3% slow client passed, and so did
  the steady flight within no step. The earlier figures, from the first
  version's 260-word flights with a jitter that repeated every seven words,
  were 780 to 797 and so on.
- **The multi-process tests.** 195 of 195 passed here on linux-debug, with
  the floors in. That is every test matching pace, paced, prediction,
  clocks_difference, stall or machine_stall, the four
  a_client_predicting_against_a_server tests, and `compiles_clean_under_clang`.
  Steps flown to the server's, then steps left out and how many of those
  were settling:
  - impaired at 100 ms: 1244 to 1244, 0 left out;
  - impaired at 200 ms: 1003 to 1004, 0 left out;
  - paced against a server behind real time: 2875 to 2875, 0;
  - with the whole machine stopped: 2292 to 2294, 0;
  - stopped alone: 2875 to 2875, 0;
  - held up unevenly: 2729 to 2731, 140 left out, all 140 of them settling.
  An earlier run of the same test left 187 out.
- **The cmake floors themselves have not been seen to fail.** The rule they
  apply is StepsCounted::within_the_floor, which the unit test sees fail.
- The tripwire hash `glideslope_cli selftest` is unchanged at
  5b8493497b1073e2. Nothing in the simulation moved. The new
  `ClockDifference::oldest_least` and `Prediction::oldest_clocks_difference`
  only read.
