### The steps owed at a join count from the copy heard, 2026-12-16

Phase 12a, "The windowed client's steps owed at a join are not counted too
many when its initiation is lost". Closed.

**What is still not true first.**
- **Measured with one copy lost, in the windowed lost scene only.** More
  copies lost, or a server not yet listening, take the same path (the
  number of the copy heard picks its time) and were not run.
- **The command-line client was changed and not measured this way**: no
  command-line scene drops an initiation. Its join scenes and session tests
  were run green.
- **The copy's number is in the clear** (docs/THREATS.md): changed in
  flight, it moves only where a client begins counting, within
  `sim::most_owed_at_a_join`.
- A session joined again (net::Rejoin) numbers its copies too, but its time
  is not kept, as before.

**What was wrong.** The server counts the steps it holds a joining aircraft
on (`steps_into_input`) from the copy of the initiation it hears first. The
window counted from the first copy it sent (#549). Every copy was the same
bytes, and the server's answer to every copy the same answer, so nothing a
client had said which copy was heard: the answer's arrival less a round
trip would, but no round trip is known before the first input, and one
over the 0.25 s between copies picks the wrong one.

**The change (protocol 37, `25`).**
- Each `HANDSHAKE_INITIATION` carries, after its Noise message, a `u16`
  numbering its copy: 0 first, one more for each resend
  (net::number_copy, net::read_initiation_copy). The Noise message is the
  same in every copy, and the server matches a repeat on it alone.
- The server's answer's payload, empty before, is the number of the copy
  that made the session (net::write_copy_heard); a resend is answered with
  the same answer, so it says that copy still.
- net::ClientSession keeps when each copy went, and `initiated_at()` is now
  the heard copy's (`first_initiated_at()` and `copy_heard()` beside it). A
  number past any sent is taken as the newest.
- **The window** counts from it unchanged, and says which copy was heard.
- **The command-line client has the same fault**, and is fixed the same
  way: its session clock began just before the first copy, and its steps
  are numbered by that clock, so with the first copy lost its catching up
  on her law counted 30 steps more than the server. Its clock now begins,
  once joined, at the heard copy's time.
- glideslope_impair gains `--drop-first-initiations N`; the windowed lost
  scene drops B's first initiation and asserts B's session was made on copy
  1, the relay's drop, and the clocks' difference within 12 steps as
  before.
- Every place a version moves: protocol.hpp, TRANSPORT.md, doc_client (its
  copies numbered and the answer's number read), test_protocol (24 added to
  the refused), test_runway_ground, server_gearstick (`25`), and the test
  stand-in server and test_rejoin, which answer initiations themselves.

**Seen red.** Linux debug, no display, the windowed lost scene with B's first
initiation dropped and the client made to count from its first copy again
(`initiated_at()` the first copy's, a deliberate bug): its clocks'
difference, first known, **-29 steps** from her law's, past the 12 allowed;
412 steps owed flown, 36 more than green's 376 (the copy heard 250 ms after
the first). Her pitch was still within 0.015 degree: the clocks' bound, not
the pitch, is what sees this. The bug was then reverted.

**Green.** Three runs in a row, the same build: all green, 121 s each;
the last's clocks' difference, first known, **1 step** from her law's, its
session made on copy 1, sent 250 ms after the first, and made 205 ms after
that copy; 376 steps owed flown; her pitch within 0.015 degree over 715
updates.

**Verification** (Linux debug, no display, under the heavy lock):
the lost scene, red and then three runs green as above; the new unit test
`a_session_counts_from_the_copy_of_its_initiation_the_server_heard_first`
(a stand-in server drops the first copy and answers the second: the copies
numbered 0 and 1, the same Noise message, and the session counting from
copy 1, 250 ms after the first), red with the same deliberate bug, green
without; then 162 neighbouring tests - every command-line and windowed
F-35B join scene, every session, handshake, rejoin, duplicate and replay
test, the protocol, envelope, transport-document and doc-client tests,
gearstick, the test-ports check, the collision-ground version check and
the three compiles-clean-under-clang tests - all green but one, which the
change had missed (`a_client_whose_first_sealed_datagram_is_lost_still_proves_its_session`
answers initiations itself) and which is green now, with the ci-shard and
cost-table checks. macOS debug's table takes the new test as awaiting
measurement (macos-debug.known unchanged).

**Cost.** The lost scene waits 0.25 s more for its session; nothing else.
