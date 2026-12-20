### The window, begun again, keeps the engines of the word she joined on, 2026-12-20

Phase 12a, "The window, begun again on her first word in the loop, keeps
the engines and flight controls of the word she joined on". **Not closed**:
she now flies on from her given engines and flight controls, but her first
correction after joining is **not** as small as a take-over's. It is 4.9 to
14.8 m, about what it was before (6.0 and 11.0 m). That is not her
prediction: flown on from her given state she was 0.2 mm from the server's
word. It is where the first word is placed while her clocks' difference is
still being learnt. A step put wrong is a step's flight, 0.6 m on final. A
take-over keeps a clock it already knows. The item stays open and names
this.

**What was wrong.** A join given her engines and flight controls
(`GIVEN_STATE`) had them put on at their step at joining (client main,
`Flight::adopt`). The window's frame loop then began her again on the
first word it heard (`Online::hear`, `Flight::adopt_to_now`), a flight's
building later: 440 to 480 steps here in debug. She was begun on that
word's motion but kept the engines, actuators and flaps of the step given.
Nothing that reached `adopt_to_now` said them.

**The change** (src/frontend/client/online.cpp, `Online::hear`).
- At joining, the window keeps her given state (`joined_given_`).
- On the first word in the loop, a join with a given state and her levers
  is begun on the given state's own motion at its own step, with her
  engines and flight controls. She is then flown on to that word on the
  levers the server holds her on until her first input, and then her
  levers' round trip as before. Her placement is measured from the given
  state's step, the step her prediction's step nought is.
- It says how far from the word that flying left her. If she is more than
  0.1 m from it (`most_flown_on_from_given_m`), the server flew her
  otherwise between the two words: other levers, air, ground or an input.
  Steps let slip are not the cause, because the server's clock counts the
  steps it flew (`Fleet::now_s()`), so they open no gap. She is then begun
  on the word as before, with her given state put back on her, tanks and
  all, and the client says so. The same happens when the given state is
  after the word, or further before it than a join may owe
  (`sim::most_owed_at_a_join`, 1,920 steps, 16 s); she is then not flown
  on at all. **Neither fallback's message is asserted**: no scene builds a
  server that flies her otherwise between the two words. Every lesson join
  takes the second fallback (below). The green scene asserts neither
  message is said.
- **Why the bound, from the draft run 50542959613.** A lesson's join comes
  2,956 to 6,772 steps after her given state, because her lessons screen
  is read before her first input. Flown on from her given state, she was
  0.6 to 6.6 m from the word, so the first fallback began her on the word
  anyway. On CI four Mosquito lessons (shards 17 to 21) then wrecked in
  their demonstration and were never told its stage 2. Locally (with FMA)
  they passed with the same fallback, so the cause on CI was not found.
  With the bound, a lesson's join is never flown on; it takes the path
  main took.
- Her first correction after joining is said ("the first correction after
  joining"), as a take-over's is.
- Under her law (an F-35B on her key) nothing changes: the first word does
  not begin her again, and her law's step is begun on before the loop.

**The scene**, `the_client_with_the_window_joining_a_learjet_on_final_begins_her_on_her_given_engines_and_flies_on_from_them`
(tests/cmake/client_joins_given_engines.cmake). A Learjet 35A on final at
YSSY 16R, joined through a relay of 100 ms each way. It holds three
things:
- she is begun on her given state more than nought steps before the word;
- flown on to the word, she is within FROM_M (1 cm) of it;
- her first correction after joining is said, with no bound on it.

It runs one more test server with `--timeout 30`, so the totals in
test_server_timeouts.cmake are now 97 and 85. Its port is 25048, with the
relay on 25049. It is costed in the seven tables at the figure of
client_join_levers_late.cmake, the same server and client.

**Figures** (Linux debug, no display, quiet machine):

| Client | Steps from the given state to the word | Flown on, from the word | First correction after joining |
|---|---|---|---|
| today's (begun on the word) | not said | (not flown) | 6.004, 10.961 m |
| the change | 470, 442, 470, 461 | 0.19, 0.17, 0.19, 0.18 mm | 4.932, 8.221, 8.221, 8.221 m |
| the change, her given engines dropped (deliberate bug) | 480 | 7.99 m | 8.222 m |

**Seen red**:
- On today's code the scene is red: it does not say she was begun on her
  given state.
- With a deliberate bug, the given state dropped both at joining and in
  `hear` (begun on its motion with the client's own engines), it is red:
  7.99 m from the word, against a bound of 1 cm. The bug was then
  reverted.

A first run of the change (14.8 m first correction) was beside another
agent's build. A probe run with a 28 s flight building (3,444 steps flown
on, 2.7 mm from the word) was beside the same build, and its first
correction was snapped at 241.7 m in a machine stall. Neither is in the
table.

**What is still not true.**
- **Her first correction after joining is not a take-over's** (0.024 mm).
  The first words after a join are compared while her clocks' difference
  is learnt, and one placed a few steps wrong is metres off. This is the
  item's verification, still open.
- **Only a Learjet 35A on final is covered.** Final is the start at which
  the server gives her a person's state at once, steady and trimmed.
  Propeller aircraft, whose engines move more over a flight's building
  (governor and manifold settling), are not covered, and neither is any
  other start.
- **On final her engines barely move during a flight's building**, so in
  this scene being begun on stale engines was not what made the first
  correction large. The change shows what it fixes as the flight flown on
  from them (0.2 mm against 8 m without them), not as the first
  correction.

**Verification** (Linux debug, under the heavy lock, DISPLAY unset): the
new scene red on today's code and with the deliberate bug, and green with
the change twice. Also green: the port, silence-timeout, shard-dealing and
macOS-cost checks; the late-levers Learjet join; the S.23 window join on
her levers; the Learjet take-over stick scene; the unsaid F-35B window
join. The selftest hash does not move, because `selftest` does not
connect.
