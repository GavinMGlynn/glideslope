# The window client, taking over on a law, flies it on to now (2026-12-08)

**The item** (Phase 12c): taking over an AI's F-35B while her STOVL law flies
her, the client with the window began its prediction on the law the server told
and flew none of the steps since: its clocks were a round trip from the law's.
Only a take-back flew them
(2026-12-08-the-window-client-taken-back-on-a-law-flies-it-on-to-now.md).

**What changed.**

- The client flies her through the steps gone by since the law was told
  (`Flight::adopt_to_now`), her engines and flight controls as given put on her
  first, on what the server holds her on until the next input.
- **Her own STOVL selector among what she is held on**, which her levers do not
  say. On the aircraft left's, off, the steps flown on began to convert her
  back and her law was then made again, asking 197 kt where the server's asked
  175: taken over jet-borne she was 2.1 degrees off in pitch, and 0.02 with no
  steps flown on at all.
- Another aeroplane taken over is a flight built afresh: the steps gone by are
  taken from the one it replaces.
- **On the server**, a client whose own aircraft the AI was flying has its count
  begun at the newest input let go, as at a take-back. Counted from the last
  applied before the hand-over, which the client keeps four seconds of, none
  were flown on. **And as many steps as have been flown since it was let go**
  (the review of #525), at a take-back too: a client sends no input while it
  asks, and one whose asking was lost and sent again flew on by 30 steps and
  more too many, counted from nought.

**Not all of what the server holds her on**: her brakes are told by nothing,
and are the client's last sent; in the air they do nothing.

**Verification** (linux-debug, client_take_over_converting.cmake, a 200 ms round
trip; `--take-over-when-under` takes her over at her speed, an event):

| | steps flown on | clocks from the law's | pitch, worst |
| --- | --- | --- | --- |
| `..._in_an_f35b_taking_over_an_ais_f35b_converting_...`, its own handed to the AI first, its asking sent 0.3 s late | 25 | -1 | 0.088 degree |
| `..._in_a_learjet_taking_over_an_ais_f35b_jet_borne_...` | 24, 25 | 0, -1 | 0.018 to 0.022 degree |

**Seen red**, each put back alone:

- no steps flown on: both, "0 steps were flown on";
- the aircraft left's selector: the jet-borne one, 2.151 degrees, over 0.5 (the
  converting one is 0.270, under it);
- the steps gone by not taken from the flight replaced: the Learjet's, 0 steps;
- the server's count left as it was: the F-35B's, 0 steps; begun at the newest
  input let go but from nought: the F-35B's, 61 steps flown on, its clocks 37 from
  the law's.

Converting across a 500 ms round trip, measured by hand: 0.21 degree, and 0.55
with none flown on.

**Tried and left out**: the first words placed by the law's step, before the
clocks' difference is known. 0.060 against 0.059 degree at 200 ms, 0.246 against
0.211 at 500 ms.

**Run with it** (linux-debug): 60 take-over, take-back and joining tests, the
repository's checks on gear and timeouts, and every source under Clang: 59
passed, and the live ChatGPT one skipped.
