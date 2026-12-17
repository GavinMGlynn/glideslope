### The command-line client counts its joins from the asking answered, 2026-12-17

Phase 12a, three items: "A rejoined F-35B's steps owed under her law count
from the rejoin's initiation", "A levers request answered after it was sent
again counts short" and "A command-line client that never asks for her
levers (plain `--predict`) still counts her join from its stay". All three
closed. Protocol 38 (`26`).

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
   (frontend::asked_step_answered). docs/TRANSPORT.md says it byte for byte;
   the full state update is 1,132 bytes, 1,162 sealed.
3. **A client asking no levers** (plain `--predict`) had no measure of its
   round trip after the giving. It now sends a `PING` of its own, by a token
   of its own (from 2^41 + 2^40), once a second until one is answered; the
   server answers a `PING` as it reads it. Its prediction waits for the
   answer, and, no input of its applied yet, flies that trip from the word
   it begins on, as her levers' trip is flown.

**Tools.** glideslope_impair's `--new-port-when-joining-again`, with
`--forge-refusal-after`: the initiation that ends the hold, and all that
client sends after, go from a new socket; what the old one gets is dropped
and counted. Refused without `--forge-refusal-after`.

**Unit tests, each seen red.**
- `a_joins_round_trip_is_counted_from_the_asking_its_answer_answers_and_not_from_the_newest_sent`
  (test_state.cpp): askings every 120 steps until answered, the first
  ignored or not, trips of 12, 60 or 90 steps each way, the server's read,
  its twenty-fifth (a `WATCH`; a `PING` at once), the reads late, the word
  begun on later, the rounding and the poll - 41,472 `WATCH` and 6,912
  `PING` combinations, built and counted. Counted from the asking answered
  every one is within -12..+7 (`WATCH`) or -7..+7 (`PING`), every placement
  reached; counted from the newest sent, every one answered after an asking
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
  from her law's step in the new session: FIGURES_REJOIN.
- `a_client_joining_a_short_s23_through_a_relay_slower_than_a_seconds_round_trip_counts_the_trip_of_the_asking_her_levers_answer`
  (600 ms each way): asked twice, begun on the first's answer; caught up
  FIGURES_SLOW; asserted at least 132.
- `a_client_asking_no_levers_joining_a_short_s23_counts_the_steps_owed_from_its_own_round_trip`
  and its twin with the giving held 600 steps: FIGURES_PLAIN; asserted
  a ping answered and at least 18 caught up.

**Seen red** (each change reverted in turn, the scenes run):
FIGURES_RED

**Still green**: FIGURES_NEIGHBOURS

**Cost.** Four scenes, estimated in the six tables (macOS debug awaits
measurement): the lost join's figure and 45 s for the rejoin; the S.23
join's figure and 10 s for the slow relay; the S.23's and the held
giving's for the two plain joins. No new server `--timeout`; the timeout
check's totals are unchanged. The selftest hash does not move: `selftest`
does not connect.
