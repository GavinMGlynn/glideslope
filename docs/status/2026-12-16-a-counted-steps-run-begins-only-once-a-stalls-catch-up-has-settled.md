### A counted steps run begins only once a stall's catch-up has settled, 2026-12-16

Phase 12a, "A counted steps run began before a stall's catch-up had
settled". Closed.

**What is still not true first.**
- **A move slower than four steps across the window is counted**, as it
  should be. That is about 2% of the server's pace. Over a long run it is
  more than the check allows, so a pace that is wrong by that much still
  fails. A move faster than that is never counted at all. The steps left out
  are now said ("N of the server's while the clocks' difference settled, not
  counted"), and only server_impaired's floor of 120 counted steps holds
  them to anything. server_paced_prediction has no floor on them yet. A
  client whose difference never settled would pass its steps check with
  nothing counted. Its metre checks still fail such a client. No floor
  was added, because none could be seen to fail here. The runs left 0 to
  187 steps out of 2,300 to 2,900.
- **The four steps were chosen from one night's samples**: those of nightly
  49522563588's two runs at 100 and 200 ms, replayed. No other run was
  replayed.
- **The words of a stall's window are still left out** as before. The run
  begins at the first word that has both left the stall's 60 words behind
  and settled. It does not begin at the 60th word on its own any more.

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
now does the counting that glideslope_cli did inline. A run ends at a
machine's stall, at a prediction begun again, and at any word whose clocks'
difference has not settled. The next run begins at the first settled word
outside a stall's window. The check's allowance is unchanged.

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
  (tests/unit/test_machine_stalls.cpp) builds five flights through the real
  MachineStalls, sim::ClockDifference and StepsCounted:
  - a catch-up climbing 21 steps over the hundred words after a stall;
  - one falling as far (each still moving 30 words past the stall's 60, and
    the test asserts that it is);
  - a 20-step jump with no stall;
  - a prediction begun again and then climbing;
  - a steady flight.
- The test holds each flight to the check's step in a hundred and two, with
  at least 120 of the server's steps counted. The steady flight must be
  counted whole, all but the 24 words before its difference is known. The
  test asserts that five flights were covered.
- **Seen to fail** with every word taken as settled once the difference is
  known (the count as it was): climbing 780 to the server's 797, falling 807
  to 797, the jump 1108 to 1128, begun again 988 to 1008. Each was outside
  its 9 to 13 allowed. Steady was 1128 to 1128 either way.
- Green with the fix: climbing 514 to 518, falling 708 to 701, jump 931 to
  931, begun again 572 to 576, steady 1128 to 1128.
- Every test matching pace, paced, prediction, clocks_difference, stall or
  machine_stall passed here on linux-debug (189 of 189). That includes the
  impaired tests: at 100 ms, 1205 steps flown to the server's 1205; at
  200 ms, 997 to 999. It also includes the paced prediction against a server
  behind real time, 2875 to 2875. Each left 0 of the server's steps out.
  The server_paced_prediction runs also passed:
  - with the whole machine stopped: 2296 to 2299, 0 left out;
  - stopped alone: 2875 to 2875, 0 left out;
  - held up unevenly: 2681 to 2683, with 187 of the server's steps left out
    while the difference settled.
- `compiles_clean_under_clang` passed (all three thirds).
- The tripwire hash `glideslope_cli selftest` is unchanged at
  5b8493497b1073e2. Nothing in the simulation moved. The new
  `ClockDifference::oldest_least` and `Prediction::oldest_clocks_difference`
  only read.
