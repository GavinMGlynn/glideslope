### The F-35B lost-datagram join flew her law on a stick of its own, 2026-12-14 - cause named and fixed

Phase 12a, "The F-35B tests moved to nightly under the busy-machine item come
back to pull requests". This closes one of its three tests. The item stays
open: the other two still need their seven nights or their own cause.

**What is still not true first.**
- **Only the command-line client is shown flying her law on the levers told.**
  The windowed client already puts its stick and prediction at
  `GIVEN_STATE`'s levers (2026-12-06). With this change, under her law and joined again on her
  key mid-flight, it is told the last input of the client before, not her
  model's levers. No windowed test joins an F-35B on a key mid-flight under
  load, so that path is compiled and not measured.
- **Her brakes are not told.** `GIVEN_STATE`'s levers do not carry them, so
  the client flies its steps before its first input on brakes off. A's were
  off here. A client before that held the brakes on would leave the two
  apart for those steps.
- **Taking over or taking back an F-35B under her law is told differently,
  not measured differently.** `GIVEN_STATE` now tells the server's held
  input there, where it told her model's levers. The command-line client's
  take-over path does not use those levers, because its inputs are not
  numbered from 0. The windowed client does use them, and its STOVL
  take-over and take-back tests pass on them (below), but no figure was
  compared before and after.

**The cause.**
`a_client_joining_an_f35b_mid_bank_with_the_first_datagrams_lost_still_begins_on_the_servers_law_state`
went past its half-degree pitch bound on four nightlies: 0.517, 0.643, 0.602
and 0.533 degrees (run 49230473280, shard 11 of 12). The earlier reading
(2026-10-29) put this down to B's 150 unselected inputs. They were not the
cause.

Client B joins on A's key. A's session is still alive: it left without a
word. The server flies her on A's last input (`held`: selector on, lever
0.7, stick centred, gear down) until B's first input arrives. B sends
nothing until its prediction has begun on `LAW_STATE`. It then flies the
steps from the law's step to its first input on `stick`, the command-line
client's initial controls: selector off, full left aileron, full power, gear
up. The server's word corrects her motion, but no word corrects her law's
state. So the client's law was converting back and rolling while the
server's held the bank.

The lost scene has more of those steps, because its law is told late. The
counter added here (`stovl: flown N steps on her law before its first
input`) gave 101 to 107 steps, 0.9 s, in every loaded run.

`GIVEN_STATE`'s levers did not carry what the server holds her on either.
They were her model's levers (`frontend::levers_of`), and a STOVL law writes
its own stick and throttle commands there. TRANSPORT.md says those levers
"are what the server holds her on until her client's first input". For a
join on her key under a law, that was not true.

**The evidence.** Linux debug, 14 busy loops on 20 threads, five runs each,
on the lost scene:

| Variant | Pitch error, degrees | Median |
|---|---|---|
| main, with the counter | 0.594, 0.565, 0.572, 0.567, 0.601 (5 of 5 red) | 49 to 71 mm |
| steps before the first input flown on A's last input (experiment) | 0.042, 0.036, 0.036, 0.037, 0.035 | 3 to 7 mm |
| this change | 0.039, 0.037, 0.037, 0.036, 0.040 (5 of 5 green) | 4 to 6 mm |

The experiment hard-coded A's last input. It changed nothing else.

**The fix.**
- **The rule.** `GIVEN_STATE`'s levers tell what the client's own
  controller starts from.
  - **Normally**, her controller's applied levers (her model's,
    `frontend::levers_of`), because the client's controller repeats the
    hand's-pace ramp from there to what it is fed.
  - **While a STOVL law flies her**, the input the server holds her on
    (`held`, through `frontend::levers_held`, from `Fleet::held_levers_of`).
    The law overwrites her model's levers with its own commands, which
    `LAW_STATE` carries.
  - The wire is unchanged, so there is no protocol bump.
  - A first version told `held` for every aircraft, on the belief that a
    fresh join's or take-over's `held` was already her levers. The C172P
    take-over disproved that (below): `held` is the target, and her model's
    levers are the controller's ramp towards it.
- **The case without a law.** A join on her key with the first datagrams
  lost is still flown on her model's levers until the first input. There
  her model's levers are the controller's applied ones, not the previous
  client's input. That costs only a transient: nothing outside the
  server's word carries over, so its updates put it right.
- **The command-line client flies it.** Begun on her law, it waits for the
  `GIVEN_STATE` of the same step, in either order. Until its first input it
  flies those levers, with her selector as `LAW_STATE` tells it
  (`frontend::selector_told`): `held_on_law_` in `Predicting::flown_on`.
- **The test asserts it.** server_stovl_join.cmake requires B to say it flew
  those steps "on the levers the server holds her on". It also requires every
  one of those twelve levers to be the same as those the server says it holds
  her on. The server prints its side ("held until its client's first input
  on ...") from `held`, not from what it told. The client prints its side
  from the controls its prediction flies: her law's selector put in and
  rounded as the wire rounds them, not the levers as told (from the review
  of #544).
- **The lost scene returns to pull requests.** Its nightly label and its
  entry in tests/cmake/nightly_tests.cmake are removed (four nightly tests
  to three).

**Seen red.**
- Main's code under load is the red for the client half: 5 of 5 runs over
  half a degree (above).
- The server half was reverted, so the server told her model's levers
  again:
  - Before the lever check was added, two loaded runs passed at 0.064 and
    0.030 degrees, with medians of 19 and 17 mm against the fix's 4 to 6 mm.
    The pitch bound alone does not catch that half.
  - With the lever check, the run failed at once: "B flew her ... on
    elevator 0.4110 ... throttle 0.2030 ... where the server held her on
    elevator 0.0000 ... throttle 0.7000". Those are her law's own commands,
    set against A's last input.
  - The revert was then undone, and the run was green.

**Searched.** "client-side prediction reconciliation hidden state not
replicated drift input before first acknowledged". Colyseus's determinism
notes and Unity Netcode's prediction edge cases say the same thing: state
outside the replicated snapshot that replay cannot rebuild diverges
silently. That is this case. The fix is to seed it from what the server
actually flew.

**Verification of the first version** (Linux debug, no display; kept for
the record, superseded below):
- The lost scene, five runs beside 14 busy loops: all green, figures above.
- Idle: the lost scene, the join scene and the windowed client's join
  scene, all green.
- 46 neighbouring tests, all green.
- `compiles_clean_under_clang`: green.

**From the review of #544.** The client's printed levers now come from what
it flies, not from what it was told.
- **Seen red again**, with the server half reverted: "B flew her ... on
  elevator 0.4112 ... throttle 0.2007 ... where the server held her on
  elevator 0.0000 ... throttle 0.7000".
- **Green** with the revert undone: B flew 62 steps on the server's held
  levers.
- `compiles_clean_under_clang` is green.
- Two tails are added to the plan beside this item: her brakes and her held
  selector not told on a join on her key, and the windowed client's join
  not measured.

**Held levers only under her law** (from #544's draft CI, run 49303893507).
`the_client_with_the_window_taking_over_an_ais_c172p_with_her_flaps_out_begins_her_prediction_with_them_where_the_servers_are`
failed on Linux debug and Windows debug.
- **What failed.** The client's prediction began her flaps at 0.3333 where
  0.2944 was expected. Reproduced here: 0.3333 against 0.2986.
- **Why.** At the take-over the server holds her on the AI's flap lever,
  0.3333. Her controller then runs the flap command to it at a hand's pace,
  so two steps later, when `GIVEN_STATE` is sent, her model's command was
  0.0167. Her flaps were running in on that command.
  - The windowed client begins its own controller from the levers it is
    told.
  - Told the applied command (0.0167), as before, its prediction followed
    the server's.
  - Told `held` (0.3333), it ran them out.
- **The fix.** `GIVEN_STATE`'s levers are `held` only while a STOVL law flies
  her: that is the case where her model's levers are the law's own
  commands, which `LAW_STATE` carries. Otherwise they are her model's, as on
  main. So every aircraft without a law is told exactly what it was told
  before. TRANSPORT.md says so. "The fix" above states the rule.
- **The command-line client's flaps take-over test** did not pass by luck.
  The command-line client takes `GIVEN_STATE`'s levers only when begun on a
  law. Elsewhere it uses `WATCH`, which this change does not touch.

**Verification of the final version** (6d3c9b27's code, rebased on main;
Linux debug, no display, under the heavy lock):
- The C172P flaps take-over test, red with `held` told for every aircraft,
  is green.
- 87 nearby tests, all green; one OpenAI test was skipped with no key.
  They cover:
  - every flaps swap test, window and command-line;
  - every take-over, take-back and join test;
  - the STOVL take-over and take-back scenes;
  - the lost-datagram and mid-bank join scenes;
  - the shard and nightly list checks, transport, threats, doc-client and
    gearstick;
  - `compiles_clean_under_clang`.
- The lost scene, five runs beside 14 busy loops: all green. Pitch within
  0.024, 0.035, 0.036, 0.029 and 0.029 degrees, medians 1 to 6 mm, 87 to
  100 steps flown on the held levers.
