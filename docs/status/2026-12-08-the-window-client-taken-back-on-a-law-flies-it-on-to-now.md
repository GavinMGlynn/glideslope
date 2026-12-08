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
(client_take_back_converting.cmake): handed to the AI slowing to the hover and
taken back 60 s in, converting, through a 200 ms round trip: 25 steps flown on,
her pitch within 0.034 degree of the server's over 583 updates. **Seen red** with
the steps not flown on: "0 steps were flown on to now, not 12 to 120".

**The pitch is held to the item's half degree, and is not the witness.** It was
under that without the fix as well, the worst after a take-back at:

| taken back at | her law's stage | not flown on | flown on |
| --- | --- | --- | --- |
| 52 s | wing-borne | 0.224 | 0.230 |
| 56 s | converting | 0.308 | 0.146 |
| 60 s | converting | 0.175 to 0.187 | 0.029 to 0.034 |

**Not explained**: what leaves 0.15 to 0.23 degree where she is taken back as or
before she begins to convert. Putting on her engines and flight controls as the
server gave them (`GIVEN_STATE`) did not change it (0.215 and 0.147), and was
taken out again.

**Left open, its own item**: taking *over* an F-35B on a law, the window client
still flies none of the steps since it.
