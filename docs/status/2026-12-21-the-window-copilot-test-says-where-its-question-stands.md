### The window copilot test's copilot never answered: its clock stood still, and now it says so, 2026-12-21

Phase 13, "The window copilot test's copilot never answered once". **Not
ticked**: what is known is that its clock stood still because its client
heard nothing more from the server; why it heard nothing is not known. The
client now says where its question stands. The item owes a month of CI runs
without the failure, which starts from this landing.

**What failed, once.** CI job 113139076125 (windows-release, 2026-10-08):
`the_client_with_the_window_asks_its_copilot_and_the_server_flies_its_route`
asked its copilot and nothing followed for the five minutes the shot waits -
no route, no refusal, the aircraft on the ground, the HUD at 0 kt and 14 ft.
The same client said `heard 0 words on its own aircraft over 0.00 s of the
server's time` and `prediction error: 0 updates compared`: past its first,
it heard no update of its own aircraft, and flew it alone, hands-off, into the
ground. A passing run here (linux-debug) hears 325 over 13 s.

**Why it never answered.** A player's copilot takes its answer `thinking_s` (10 s) past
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

**Reproduced, explicitly, and now a test.**
`the_client_with_the_window_cut_off_from_its_server_says_its_copilots_clock_stood_short_of_its_answer`
(client_copilot_cut.cmake, `-DCUT=150`, port 25160 and its relay 25161): the
client asks a second in, and a relay (`glideslope_impair
--cut-after-client-sealed 150`, new: everything from the server dropped once
the client has sent 150 sealed datagrams, its inputs at 30 a second) cuts it
off from its server, at a point in its flight, not a time of the relay's.
As on CI, the copilot is asked and nothing follows; the test asserts that it
was asked, never answered, the relay cut something, and the client said
`its copilot at the shot: a question out since A s of the session's clock,
which its own aircraft's newest update heard puts B s on, its answer taken
from 10.0 s on; the model's answer has come`, with B under 10. First seen as
a probe (a wall-clock gap): A 5.525, B 8.317.

**The change.** `PlayersCopilot::standing` says where its question stands:
asked when on the session's clock, how far that clock has gone since, when
its answer is taken, and whether the model's answer has come (or never
asked, nothing out, or its ground not had). The window client prints it with
its shot when its copilot's route was not sent and flown, and
`client_copilot.cmake` puts it first in that failure. So a run that fails so
again names which it was: the clock stood (nothing heard of its own
aircraft), or the model's answer never came.

**Verified.** The two window copilot tests already there pass on linux-debug (60 s, 86 s),
and `compiles_clean_under_clang` passes. The new test is green here (39 s), and
was seen red ("the client did not say where its copilot's question stood")
with the client's print of it changed so that the line the test reads was
not printed; reverted. **Its shot waits 20 s, not five minutes**: a test
flag, `--test-copilot-wait S` (1 to 300 whole seconds, 300 unless given),
bounds how long of the flight past its tick the shot waits for its copilot's
route; the clock stands still some 4 s past the asking, so five minutes was
waiting for what cannot come. Its refusals are walked
(`the_client_refuses_a_copilot_wait_of_*`: a word, a number with a word after
it, nought, a negative, 301), seen red with the bound at 400 (301 taken: the client ran on, opening its window, until stopped).
The other two window copilot tests do not use it and wait their five
minutes as before (51 s and 85 s here). CI costs are estimates, dated in
each table's header.

**The client joins again when its server lets it go**, as the ticked item
"a client the server has let go cannot come back" has it (`the_client_with_the_window_stalled_past_the_timeout_joins_again_by_itself`
stalls it past the server's timeout). Cut off one way, as here, the
client is not silent to its server: the server goes on hearing the client's inputs and never
lets it go, so there is nothing to join again from - not that item's case,
and no regression of it.
