### A plain `--predict` join under load is placed by the server's backlog at her word, 2026-12-21

Phase 12a: "A command-line client that never asks for her levers". **Still
open; nothing in the code changes.** The earlier note's likely term - the
steps the server owes at the word she begins on - is now measured against
each run's placing, and it is most of it.

**Measured** (linux-debug, x86-64-v3, the S.23 plain joins of
`client_joins_s23_flaps_out.cmake` beside 40 busy loops: the earlier note's
six runs and six more, with diagnostic lines in `glideslope_cli` and
`glideslope_server` since taken out). "Owed" is what the server's
`--test-say-owed` line said with the word she began on; "caught up" is the
steps her prediction flew from that word (her inputs after the one it says
applied - in 9 of the 12, none applied yet, so all since her stay began); "placed" is her clocks' difference, first
known, from that word.

| run | giving | owed | caught up | placed | placed - owed + caught up |
|---|---|---|---|---|---|
| 1 | held 600 | 315 | 163 | +182 | 30 |
| 1 | none | 0 | 312 | -280 | 32 |
| 2 | held 600 | 321 | 301 | +49 | 29 |
| 2 | none | 0 | 300 | -306 | -6 |
| 3 | held 600 | 10 | 322 | -277 | 35 |
| 3 | none | 0 | 214 | -153 | 61 |
| 4 | held 600 | 298 | 301 | +43 | 46 |
| 4 | none | 219 | 243 | +5 | 29 |
| 5 | held 600 | 252 | 279 | -1 | 26 |
| 5 | none | 296 | 324 | 0 | 28 |
| 6 | held 600 | 0 | 27 | -2 | 25 |
| 6 | none | 314 | 235 | +106 | 27 |

**Her placing is the backlog less her catch-up, plus a round trip and a
little.** What is left once the backlog is put back and her catch-up taken
off is 25 to 35 steps in 9 of the 12 runs: the relay's round trip (24 steps)
and up to 11 more. The three outside it: -6, where the server let 76 steps
slip between the word she began on and the one that placed her (its clock
lost 104 on the wall's); and 46 and 61, not yet explained. So a count of
`owed + round trip` at her word (the relay's 24 steps), in place of every
input since her stay began, would have placed her +1 to +11 steps off in
those nine, and -30, +22 and +37 in the other three. That would still be out
of the item's 6 steps in 5 runs of 12: those three, and run 1 none (+8) and
run 3 held (+11). (Corrected from the review of #579: first written as 0 to
+11, -36, +16 and +31, and 3 of 12.)

**Why the count is wrong now.** Quiet, she begins on her first word, and her
inputs since her stay began are the round trip. Beside the loops she begins
seconds later (the word she began on 2.0 to 5.4 s into the session, her
model not yet built), and flies every input she sent after the one the word
says applied - in most runs none was, and that is all of them, 163 to 324
steps; run 6 held, begun on a word with her 45th input applied, flew 27 and
was placed -2 - while the server's word says nothing of how many steps it will fly
before an input sent now is flown: its backlog. In 3 of the 6 runs traced
with the server's own lines, the first of her inputs it flew - sent as her
stay began - was flown 6, 25 and 111 steps after the word she began on: read
seconds late, so what it has flown of hers says nothing of its backlog at
that word either.

**The choice, by measurement.** Beginning her count on a word sent after
her model is built does not help: the backlog is at whatever word she begins
on (0 to 321 steps in these runs). Four runs had none owed: three of them
(runs 1 to 3 without the giving held) were still -153 to -306 off from flying
all her inputs since her stay began; the fourth, run 6 held, was -2, having
flown only 27. The
server's backlog at the word, told to her (a new field, protocol 42), with
her count `owed + her round trip`, removes the hundreds of steps. A plain
client still needs its round trip in steps from somewhere (the session's
ping), and the three outlying runs say even that leaves the 6 out of reach
under this load; whether the item's bound is reachable at all beside 40
busy loops is for the owner, as the levers' own scene, counted from the
asking, was out of -12..+7 in 6 of 11 loaded runs (2026-12-17 note).

**Searched** before writing this: "client-side prediction join
synchronisation server tick input buffer client ahead" and "game server
tick backlog catch up client prediction tick offset estimation". Unity
Netcode's time synchronisation and gamedev.net threads (696756, 704579)
describe a client placed ahead by the round trip and a server that reports
how early or late each input arrived, or a recommended offset - the same
term as the backlog here, said by the server, not inferred by the client.

**Traces**: `scratchpad/plain-predict-backlog-at-word/` (diagnostic diff,
the six new runs' output, `table.sh` and its table) beside the earlier
runs in `scratchpad/plain-predict-counts-what-slipped/`.
