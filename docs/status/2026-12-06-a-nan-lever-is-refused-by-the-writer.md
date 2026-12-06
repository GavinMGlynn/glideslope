# A lever that is not a number is refused by the writer (2026-12-06)

**The item** (Phase 12c, from the review of #512): her levers' writer
(`net::write_levers`) quantised every lever without checking it, and
`std::lround` of a NaN is undefined - in a state update's watched controls
(`WATCH`'s) and, since protocol 29, a `GIVEN_STATE`'s alike.

**What changed.** `net::write_state` and `net::write_given_state` refuse
levers that are not numbers (a NaN or an infinity in any of the fourteen,
the gear, speedbrake and held trim where said), as they already refused
every other number that is not one. A refused given state was already sent
as none. A refused state update would have been no update at all while its
client watched her, so the server now writes it again without the watched
controls and says so, once a second at most ("aircraft N's levers could not
be written to a client watching her; its update sent without them").
TRANSPORT.md says a lever that is not a number is never written.

**Verification.**

- `a_lever_that_is_not_a_number_is_refused_by_the_writer_in_a_watch_and_a_given_state`
  (test_state.cpp): each of the 14 levers set to a NaN, +infinity and
  -infinity, 42 cases counted, refused by both writers; the same levers as
  numbers written by both.
- **Seen red**: with both checks disabled, it failed on the first case,
  "a state update with lever 0 nan is not written"; restored.
- The state, given-state and watch unit tests (16), linux-debug: passed.

**Not tested**: the server's fallback (an update without the watched
controls) runs only where an aircraft's levers are not numbers, which no
flight model on the server is known to produce; it is a dozen lines beside
the writer's refusal.
