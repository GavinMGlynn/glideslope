# The window client, taken back on a law, flies it on to now (2026-12-08)

**The item** (Phase 12c, found 2026-12-04): taking back an F-35B whose STOVL law
flies her, the client with the window began its prediction on the law the server
told (`LAW_STATE`) and flew none of the steps since. Her law ran a round trip
behind the server's. glideslope_cli had been mended that day
(2026-12-04-taken-back-converting-back-her-pitch-within-half-a-degree.md).

**What changed.** `client::Flight` keeps the input of each step gone by on a
server, whoever flew her, the newest four seconds of them (`let_pass` while the
AI has her, `step` otherwise). `Flight::adopt_to_now` begins her on the law and
flies her through those since the one it was told at, counted by glideslope_cli's
rule (`frontend::steps_owed_on_law`). None are flown where the input the server
counts from began longer ago than the steps kept. The client says the steps
flown on, and her worst pitch error since.

**Verification** (linux-debug).
`the_client_with_the_window_taking_back_its_f35b_converting_flies_her_law_on_to_now_and_predicts_her_pitch`
(client_take_back_converting.cmake), through a 200 ms round trip: handed to the AI
slowing to the hover, and taken back once under 107.5 m/s
(`--take-back-when-under`), converting. 25 steps flown on; the clocks' difference,
once known, 1 step from the one the law implies, held to 12; her pitch within
0.045 degree of the server's over 590 updates, held to the item's half degree.
**Seen red** with none flown on: the clocks' difference 23 steps from the law's.

**The clocks are the witness, not the pitch**, which was under half a degree
without the fix too. The worst after a take-back, 200 ms round trip:

| taken back at | her law's stage | not flown on | flown on |
| --- | --- | --- | --- |
| 52 s | wing-borne | 0.224 | 0.230 |
| 56 s | converting | 0.308 | 0.146 |
| 60 s | converting | 0.175 to 0.187 | 0.029 to 0.034 |

**Not explained, its own item**: taken back as she begins to convert across a
**500 ms** round trip, her pitch was 0.62 to 0.76 degree off with the steps flown
on (under 109 and 107 m/s), and 0.12 to 0.16 between them (108). Across the
longer round trip she has slowed further by the time the server gives her back:
under 109 her law is told converting there, and not yet across 200 ms. It is there from
the first words compared and stays (0.47 degree). Three things were tried, none
of which changed it: her engines and flight controls put on as the server gave
them (`GIVEN_STATE`); her filters' histories put back by every replay
(2026-12-08-every-replay-restores-the-manifold-and-the-integrators.md, kept); and
the prediction told its clocks' difference from the law, so that the first words
were placed by it.

**From the review**: the test took her back by the client's own ticks and held the
steps flown on between 12 and 120; both are replaced as above. Her pitch figure is
begun again with each prediction.

**Left open, its own item**: taking *over* an F-35B on a law, the window client
still flies none of the steps since it.

**Run with it** (linux-debug, with the filters and actuators put back): 168
tests - the repository's own checks, and the prediction, take-over, take-back,
joining, F-35B, F-22A, protocol and selftest tests - all passed.
