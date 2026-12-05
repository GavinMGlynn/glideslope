# The stale-imagery shots are held to what their pace does not change

**What was asked.** `a_shot_of_the_c172p_on_the_ground_with_its_stale_imagery_refused_writes_its_frame_and_exits_0`
failed once on CI's Rocky 9 linux-release (run 47497844937, #507's full
run): its first shot was refused 46 imagery tiles where it is usually 27, and
its second asked again for 27 of them. The test held an aircraft's shot to
asking again for every stored tile. Verification: where the extra tiles came
from named, and the test holding to the tiles that shot asks for, 20 of 20
runs here.

**Where they came from: the shot's pace.** Pinned to one core here
(`taskset -c 0 ctest -R ..._c172p_..._stale_imagery_refused`, linux-release),
the first shot stored 45 or 47 tiles in 4 of 5 runs. Run 3 failed exactly as
CI did, 47 stored and 27 asked again, and its not-asked list was CI's own
tiles (11/1471/4029, 9/367/1006, 10/735/2013 and the rest, zooms 7 to 12).
At full speed the shot's deepest imagery is zoom 9 (4 tiles); slowed, it
goes on down to zoom 12 and asks those levels' imagery too, and the second
shot, at its own pace, may not. Which tiles the second
shot asks for depends on its own pace in the same way. A probe counting the
second shot's tiles that were never stored found 0 in 4 runs at full speed
and 0, 0, 0 and 2 on one core. One full-speed run with the agent's build
beside it asked 26 of 27. So neither "every stored tile asked again" nor
"nothing asked that was not stored" holds whatever the pace.

**What changed.** `tests/cmake/imagery_stale_refused.cmake` holds the
aircraft's shot as it already held the terrain shot: at least one stored
tile is asked for again (otherwise nothing was tested, and it fails, as
before). The tiles left out, and the tiles asked for that were never stored,
are said on the test's output. What it tests is unchanged: a stale tile,
refused when it is asked for again, ends no run.

**A stronger floor, tried and not taken** (the review's suggestion): every
stored tile at the deepest zoom asked again. It held at full speed (zoom 9,
4 of 4) and failed slowed: 6 of the 10 zoom-12 tiles stored asked again in
one run, and none of 6 in another. No fraction is offered either: one
full-speed run asked 26 of 27, a slowed one 27 of 47, so any fixed fraction
above 57% fails a run seen. The floor that holds is one or more.

**Verification.** 20 runs here, linux-release, all passed:

| runs | stored | asked again | asked, never stored |
|---|---|---|---|
| 1-10, full speed | 27 each | 27 each | 0 |
| 11-20, one core | 27, 45 or 47 | 27 or 45 | 0, 2 or 20 |

Runs 14 and 20 (45 stored, 27 asked again) would have failed the old rule.
Before the change, 20 runs at full speed were all 27 of 27, and 5 on one
core gave the failure above once.

The state hash does not move: no code changed.
