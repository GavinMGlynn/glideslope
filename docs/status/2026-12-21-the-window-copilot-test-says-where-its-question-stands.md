### The window copilot test's copilot never answered: the cause named, and said, 2026-12-21

Phase 13, "The window copilot test's copilot never answered once". **Not
ticked**: the cause is named and the client now says it, but the item owes a
month of CI runs without the failure, which starts from this landing.

**What failed, once.** CI job 113139076125 (windows-release, 2026-10-08):
`the_client_with_the_window_asks_its_copilot_and_the_server_flies_its_route`
asked its copilot and nothing followed for the five minutes the shot waits -
no route, no refusal, the aircraft on the ground, the HUD at 0 kt and 14 ft.
The same client said `heard 0 words on its own aircraft over 0.00 s of the
server's time` and `prediction error: 0 updates compared`: past its first,
it heard no update of its own aircraft, and flew it alone, hands-off, into the
ground. A passing run here (linux-debug) hears 325 over 13 s.

**The cause.** A player's copilot takes its answer `thinking_s` (10 s) past
the asking **on the session's clock**, which it reads from the newest update
of its own aircraft heard (`PlayersCopilot::look`, frontend/players_copilot.hpp).
The playback answers at once; but with no update heard, that clock stood at
the asking, and the answer was never taken. Why that client heard nothing of
its own aircraft is not recoverable: the server's output is not in the log
(it is the client's standard input), and the client's own-word path has been
rewritten since (frontend/own_words.hpp, the paced join). Ruled out on the
way: a recording not matched (that throws, and the client says it); its
ground not had (said, `no copilot: its ground could not be had`); a fetch that
hangs (every HTTP request has its connect and stall timeouts, and the cache's
reads do not wait on other processes); the server blocking on a full pipe to
the client's standard input (a whole run prints 2.2 KB here; libuv's pipes
hold 64 KB).

**Not seen again.** Every failed CI run from 2026-10-07 to 2026-12-21 (664,
`gh run view --log-failed`) was searched for this test and the hand-over one:
the only failures were this one, and two on 2026-10-08 of another cause (a
step of 5.3 and 5.7 m at the switch, runs 37798907886 and 37803564427); the
rest were macOS skips.

**Reproduced, explicitly.** The test's script, run through
`glideslope_impair --gap 985000 --every 1000` (everything from the server
dropped from 15 s after the relay starts): red as on CI - asked, the shot drawn
300 s past its tick with the route not sent - and the client now says why:
`its copilot at the shot: a question out since 5.525 s of the session's
clock, which its own aircraft's newest update heard puts 8.317 s on, its
answer taken from 10.0 s on; the model's answer has come`.

**The change.** `PlayersCopilot::standing` says where its question stands:
asked when on the session's clock, how far that clock has gone since, when
its answer is taken, and whether the model's answer has come (or never
asked, nothing out, or its ground not had). The window client prints it with
its shot when its copilot's route was not sent and flown, and
`client_copilot.cmake` puts it first in that failure. So a run that fails so
again names which it was: the clock stood (nothing heard of its own
aircraft), or the model's answer never came.

**Verified.** Both window copilot tests pass on linux-debug (60 s, 86 s),
and `compiles_clean_under_clang` passes. The probe above is the red. No new
test: the existing two are the ones this guards.

**A tail, not taken here**: a window client that hears nothing from its
server for five minutes says nothing of it at the time, and does not join
again (the probe's client did not); that is its own item if wanted.
