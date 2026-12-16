### The windowed braked join scene keeps her off the ground, 2026-12-16

Phase 12a, "The windowed braked join scene keeps her off the ground".
Closed.

**What is still not true first.**
- **Converted back, her law lets go, and nobody flies her.** Wing-borne
  again with her selector off, the controls are the pilot's
  (sim::Controller), and the window's pilot in this scene touches nothing:
  stick centred and no trim at about 200 KCAS, she went from some 1,700 ft
  above the ground into it within about 17 s. That is the scene's pilot,
  not her law, and is not changed here. The scene now keeps her jet-borne
  past B's flight instead. A person joining on her key as she converts
  back would meet the same dive. Whether it is her untrimmed model, the
  law's hand-over of the stick, or a bug is left to a plan item added for
  it (from the review of #551).
- **The margin is about 16 s, and the join time under load sets it.** B's HUD
  reads 151 to 152 KT at its end. At 3 kt a second she is another 16 s short of
  200 KCAS. A join slower than these runs' by that much would bring her
  conversion back into B's flight.
- **Jet-borne, she barely reaches her conversion speed.** Her law asks
  past 200 KCAS, but at this loading and height she hangs at 192 to 199.9
  KCAS. Whether she gets to 200, and so converts back, depends on the
  build's floating point. The scene no longer stands on that edge. Nothing
  else was looked at for it.

**What was wrong.** Not timing, and not release being faster. A put her
selector off 2,100 inputs after selecting, which was about 9 s after she
had converted. By then she was jet-borne at 199.4 KCAS here (199.9 in an
`-march=x86-64-v2` build), a fraction of a knot under her conversion
speed. Asked back to wing-borne flight, her law converts her back once she
is at 200 KCAS:
- here she never got there inside the scene. B was given her in stage 2
  and finished at 191 to 192 KT;
- on CI's linux-release (Ubuntu and Rocky 9) she did. She was converting
  back (stage 1) by the time B was given her, was wing-borne within
  seconds, and her law let her go to the window's hands-off stick. The
  server's ground judge wrecked her and began her again 12.5 km off.

**The change.**
- glideslope_cli gains `--stovl-off-braked-below KT`. With
  `--stovl-off-braked-at N`, it puts her selector off and her brakes on at
  the first input at least N after selecting at which her prediction's law
  flies her jet-borne under KT KCAS. That is an event, not a count of
  inputs. Its leaving line now says the KCAS it put them on at.
- client_stovl_join.cmake's braked scene uses `--stovl-off-braked-at 0
  --stovl-off-braked-below 60`. Her law gathers her back at 3 kt a second,
  so she is jet-borne some 45 s, past B's 30 s. It now requires:
  - A to have put the brakes on in stage 2 under 60 KCAS;
  - B to be given her in stage 2 (it was "not wing-borne");
  - in every scene that flies on (lost, braked, heavy), B's line "0 words on
    its own aircraft said it was a wreck".
- It comes back to pull requests: its `nightly` label and its entry in
  tests/cmake/nightly_tests.cmake are removed (NIGHTLY_COUNT 3).
- The command-line braked scene (server_stovl_join.cmake) was built the
  same way, at 199.4 KCAS, and was given her in stage 2 here (from the
  review of #551). It now puts the brakes on under 60 KCAS too, and
  requires stage 2 and A's line saying so. It already refused any word of
  a wreck.
- `--stovl-off-braked-below` without `--stovl-off-braked-at` or
  `--stovl-braked-at` is refused, as its siblings are.

**Seen red.** Release (x86-64-v3) builds never cross the edge here: the old
scene with the wreck check was green three times beside 14 busy loops, and
once more in an x86-64-v2 build. So the edge was moved on purpose. In
src/sim/transition.cpp the conversion back was let happen at 10 kt under her
conversion speed, and the old scene was run with the new wreck check. It
failed as CI did: A left in stage 1 at 199.451 KCAS, B was given her in
stage 1, and "125 words on its own aircraft said it was a wreck". The worst
correction was 12,497 m, and her pitch was 43.1 degrees out. With the same
deliberate bug, the new scene was green: the brakes went on at 59.942 KCAS,
B was given her in stage 2 and finished at 150 KT, with no wreck and pitch
within 0.017 degrees. The bug was then reverted.

**Green.**
- **Linux release**, no display, beside 14 busy loops on 20 threads: ten
  runs of ten green, 174.6 to 175.7 s each. The brakes went on at 59.94
  to 59.99 KCAS. B was given her in stage 2 every time and finished at
  151 to 152 KT. Her pitch was within 0.015 to 0.018 degrees over 715 or 716
  updates; the median was 0 to 1 mm and the worst 1 to 307 mm. No word of a
  wreck in any run.
- **Linux debug**: green in 197 s. The brakes went on at 59.934 KCAS, she
  was given in stage 2, and 366 steps owed were flown on the held line.
  Her pitch was within 0.015 degrees over 716 updates, the median 0 mm and
  the worst 2 mm. No word of a wreck.

**Verification** (no display, under the heavy lock): the ten loaded release
runs and the debug run above. Then 21 neighbouring tests on Linux debug,
all green:
- all nine F-35B join scenes, the command-line ones and the window's (join,
  lost, braked, heavy, mid-bank or hovering);
- the test-ports check;
- every preset's shard check and the shard-row check;
- the three compiles-clean-under-clang tests.

**After the review of #551** (the command-line braked scene built under
60 KCAS too, and the lone `--stovl-off-braked-below` refused): that scene
was green in three Linux release runs beside 14 busy loops (173.7 s in the
first), with the brakes on at 59.94 to 59.96 KCAS and B given her in stage
2. The same 21 neighbours were green again on Linux debug. Given
`--stovl-off-braked-below 60` alone, glideslope_cli says "needs
--stovl-off-braked-at or --stovl-braked-at" and exits 2.

**Cost.** About unchanged. B is given her some 60 s later on the
session's clock (137 s, against 78 s before), but the whole scene took
175 s here on Linux release (the table has 181) and 197 s on Linux debug
(191). Why the later join costs so little was not looked into. The cost
tables are left as they are.
