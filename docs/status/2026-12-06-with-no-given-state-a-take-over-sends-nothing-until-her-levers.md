# With no given state, a take-over sends nothing until her levers are said (2026-12-06)

**The item** (Phase 12c, from the review of #514): where the server says
her given state is none (`GIVEN_STATE` none, said only when it cannot
write or queue hers) and her `WATCH` goes unanswered, the window client
gave up asking for her levers after a minute, took her up anyway, and sent
the stick of the aircraft it left: an AI's Learjet taken over as she
retracts her gear had it lowered.

**What changed.** `client::Online::heard` no longer gives up asking for her
levers at a take-over or joining again: it asks once a second until they
are said, and `Online::fly` sends nothing meanwhile (as it already did for
the minute), while the server holds her on her own levers until this
client's first input (`Fleet::take_over`). At a minute it says once
"the server has not said aircraft N's levers in a minute of asking; nothing
is sent until it does". Two switches for a test: `--test-given-unsaid` (her
given state taken as none, as `joined_by` takes the server's none) and
`--test-levers-unsaid-asks N` (every update's word on her levers dropped
until she has been asked N times); the client then says "aircraft N's
levers said by a WATCH, asked K times".

**Verification.**

- `the_client_with_the_window_taking_over_an_ais_learjet_with_no_given_state_and_her_levers_said_late_sends_nothing_until_them`
  (client_take_over_stick.cmake, `PILOT=asked`, linux-debug): her given
  state none and her levers dropped until asked 3 times. Said once asked
  3 times; 12 of 12 levers sent as told, 7 differing from the stick's own;
  the server held her gear up until her first input and was sent up in
  it. Her first correction after, 26.4 mm, is held to 0.1 m: begun
  without her given state, her prediction is not flown on from it as
  `stick`'s and `unsaid`'s are (held to 0.5 mm).
- **Seen red**: with the give-up put back at 1.5 s (shorter than the three
  askings), the server's first input since the take-over carried gear
  10000/10000, down - the aircraft left's stick - and the test failed on
  it. Reverted.
- The take-over, take-back, joining-again and request-budget window
  client tests (19, `client_with_the_window.*(take|join|levers|requests|swap|hand)`),
  linux-debug: 19 of 19 passed.

**Left open, its own item**: a *first* join (`Online::join`) still gives up
asking her levers after a minute and flies the client's own stick; and
glideslope_cli, which takes no `GIVEN_STATE`, asks by `WATCH` as before.

**From the review.** One asking served four swaps: a take-over, joining
again, a take-back and resuming after a let-go. In the last two the stick is
already this aircraft's and is sent throughout, and her prediction waits on
her levers (`resuming_`), so never giving up would never begin it again: those
two keep the minute's give-up, as before. Only while a take-over or joining
again waits to be taken up (`taken_`) is it never given up. The `asked`
test's first correction is held to 0.1 m, not only said; a stale "or given
up" comment on `taken_over` mended.

**On the full run** (47587208167): one failure, not this change's -
`a_server_behind_real_time_hears_every_client_and_lets_none_go_that_is_joining`
(glideslope_cli and the server, which this change does not touch): the
server 3,016 steps behind and the four aircraft banked 2 to 58 degrees in
their clients' twenty seconds. Passed 5 of 5 here and 3 of 3 on two loaded
cores (2,134 steps behind). Its own Phase 12c item.
