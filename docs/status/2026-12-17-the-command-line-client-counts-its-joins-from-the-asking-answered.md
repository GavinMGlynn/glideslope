### The command-line client counts its joins from the asking answered, 2026-12-17

Phase 12a, three items: "A rejoined F-35B's steps owed under her law count
from the rejoin's initiation", "A levers request answered after it was sent
again counts short" and "A command-line client that never asks for her
levers (plain `--predict`) still counts her join from its stay". All three
two closed; the third **not closed**: quiet it counts right as it was, but
beside load its placement is not within the 6 its verification asks.
Protocol 38 (`26`).

**What is still not true first.**
- **The window client** sends its `WATCH` unnumbered (0) and does not read
  the number back; it does not resend while unanswered the way
  glideslope_cli does, and its own join on her levers is another item's
  (another agent's). It reads protocol 38's longer watched controls.
- **A loaded server** still moves every placement, as the levers' status of
  this day says; nothing here changes that. The scenes assert the client's
  own counts (its catch-up, its situation), which held beside load before,
  and the placements quiet; each rule's bound is held in a unit test.
- **A rejoin from the same port while the server still has the session** is
  dropped by the server, as before (an address with a session gets no
  other); the scene builds a client joining again from a new port, as a NAT
  that rebound it shows it. A client let go for real is given a fresh
  aircraft, with no law flying her, so the law path is not reached there.
- **The SLIPPING scene's semantics are untouched**: the levers path still
  counts the trip of a `WATCH`, now of the one answered.

**What was wrong, and the change.**
1. **A session joined again** (net::Rejoin) kept no time for its own
   initiation, so the stay after it counted the steps owed under her law
   from its own start, a round trip and more short. Rejoin now keeps when
   each copy went and, joined, which the answer says was heard first
   (`initiated_at`, `copy_heard`); net::ClientSession keeps that as
   `joined_again_initiated_at()`, and glideslope_cli hands it to the stay
   after a rejoin (not after going back to the old session), as it hands
   the first session's to the first stay. It says on standard error
   `copy N of its initiation joining again heard first`.
2. **Her levers answered after she asked again**: glideslope_cli asks for
   her levers again each second while unanswered, and counted the round
   trip from the newest asking. Through a link slower than a second's round
   trip, the levers answering the first were counted from the second, up to
   120 steps short. **Protocol 38** numbers each `WATCH` (a `u16` after the
   aircraft) and the watched controls in a state update carry the number of
   the newest asking the server took (a `u16`, last); glideslope_cli keeps
   each asking's step by its number and counts from the one answered
   (frontend::asked_step_answered). An answer carrying 0 (unnumbered) or a
   number it did not send counts from the newest asking, the count before,
   rather than none (from the review). **And a lost answer still counts
   short**: the server echoes the newest asking it took, so where the first
   update with her levers is lost and the next is sent after a second
   asking arrived, she counts from that second, as before - the shorter
   count. docs/TRANSPORT.md says it byte for byte;
   the full state update is 1,132 bytes, 1,162 sealed.
3. **A client asking no levers** (plain `--predict`) was not a round trip
   behind. It sends inputs from its stay's start, and the word it begins on
   - the first with her, no input of its applied - comes a round trip after
   that start, so the steps it flies from that word, its inputs since, are
   the round trip, the giving held or not (it comes before the answer the
   stay begins on). Measured: placed 0 and -1 steps, 24 and 25 caught up,
   giving held 600 steps and none, as it was. **Tried, and dropped**: a
   `PING` of its own to measure the trip, which flew the same 24 steps and
   delayed every plain prediction's start by a round trip. The scenes now
   hold the catch-up, seen red with those inputs not flown.

**Tools.** glideslope_impair's `--new-port-when-joining-again`, with
`--forge-refusal-after`: the initiation that ends the hold, and all that
client sends after, go from a new socket; what the old one gets is dropped
and counted. Refused without `--forge-refusal-after`.

**Unit tests, each seen red.**
- `a_joins_round_trip_is_counted_from_the_asking_its_answer_answers_and_not_from_the_newest_sent`
  (test_state.cpp): askings every 120 steps until answered, the first
  ignored or not, trips of 12, 60 or 90 steps each way, the server's read,
  its twenty-fifth, the reads late, the word
  begun on later, the rounding and the poll - 41,472 combinations, built
  and counted. Counted from the asking answered every one is within
  -12..+7, every placement reached; counted from the newest sent, every one answered after an asking
  again (asserted more than a quarter of the space) is out. Red with the
  answered asking taken as the newest: placements to +127.
- `a_session_joined_again_keeps_when_the_copy_the_server_heard_first_was_sent`
  (test_rejoin.cpp): three copies, each heard first, and a number past any
  sent; the time kept lies within the clock reads bracketing that copy's
  sending and no other's. Red with the first copy's time kept.
- The watched controls' and `WATCH`'s numbers read back, past 32,767.

**Scenes** (linux-debug, no display, a 100 ms relay unless said):
- `a_client_joining_an_f35b_again_from_a_new_port_counts_the_steps_owed_from_the_initiation_it_joined_again_by`
  (server_stovl_join.cmake, SCENE=rejoin): B joined as in the join scene
  is forged a refusal once 400 datagrams have come to it, believes it,
  joins again from a new port, and the server takes the new session over
  on her key, her law still flying her. Its clocks' difference, first known,
  from her law's step in the new session: 1 and 0 steps in two runs.
- `a_client_joining_a_short_s23_through_a_relay_slower_than_a_seconds_round_trip_counts_the_trip_of_the_asking_her_levers_answer`
  (600 ms each way): asked twice, begun on the first's answer; caught up
  145 and 144, placed 0 and 1 steps off; asserted at least 132.
- `a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_as_a_round_trip`
  and its twin with the giving held 600 steps: placed 0 and -1 steps off, 24 and 25 caught up (with the ping
  tried, 0 and 0, 24 and 24); asserted at
  least 18 caught up, placement said.

**Seen red** (each change reverted in turn, the scenes run):
- The rejoin's initiation not handed to the stay after it (as before):
  **26 steps** from her law's, 17 caught up.
- Her levers counted from the newest asking (as before): **24 caught up**,
  placed **121 steps** off.
- A plain join flying none of its inputs since its stay began: 0 caught up,
  placed **24 and 23 steps** off.
- Each reverted; the unit tests' reds are above.

**Still green** (linux-debug, no display): 33 tests - every command-line
S.23 and F-35B join scene, the session's joining-again, going-back and
forged-refusal tests, the gearstick, protocol-version and transport
document tests, the unit tests above - and the three
`compiles_clean_under_clang` thirds; the port and timeout checks.

**Beside 40 busy loops on 20 threads, six runs each** (from the review):
- The rejoin: **2, 2, 1, 1, 0 and 0 steps** from her law's - the 12 held.
  In two runs her worst prediction error passed the scene's 5.6 m (20.1 and
  9.0 m), a bound the join scene's; a new plan item.
- Plain, no giving held: placed 19, -137, -1, -209, -1 and 64 steps off,
  206 to 280 caught up; with the giving held: 4, 4, 51, -307, 2 and -247.
  The prediction began 2 to 4 s in, not 0.5 s, with hundreds of steps to
  catch up. So the 6 is not held: the scenes say the placement, and the
  item stays open with that named. With the giving held, the server held
  it two or three times in three runs - the client let go under load and
  joining again - which the scene's once-only check refuses (the new item).
