# A client taken back after a stall starts from the pace it learnt

2026-12-15. A Phase 12a item, ticked; a second cause found in the same
nightly is its own item, not done.

## The failure

Nightly 49522563588, macOS debug: 2 of 200 runs of
`prediction_interpolation_and_the_player_limit_hold_at_200_ms_with_jitter_and_loss`
failed the steps-paced check (`server_impaired.cmake`): "555 flown here while
the server flew 602" and "570 ... 590", where the server's hundredth and two
are allowed. New: none of some 460 earlier nightly runs had it. A starved
runner (some 600 server steps counted against the usual 984 to 1224), C172P;
the STOVL changes of #544 to #547 are not in its path.

## The cause in the code (run 2, 555 to 602)

`sim::Pacing::hold`, called when a prediction begins again (a take-back or a
take-over), cleared what the loop was held to but kept `pace_` - the pace
*being steered at*, the learnt pace (real time plus the integral) and the
proportional part on the difference of the prediction now gone. A stall 0.6 s
before the hand-over (a low sample, 414 to 245) had steered it to 0.77. That
pace was flown from the take-back until the new prediction's first words
(`flown_in` flies `pace_` while nothing is held), and `heard` then took it as
the integral ("bumpless"), so the new loop started from a pace learnt from
nothing. The new prediction's held difference moved 1927 to 1974: 47 steps,
the 47 missing.

## The fix

`Pacing::hold` sets the pace to `Pacing::learnt()` (new: `1 + integral`,
clamped to what may be flown; `flown_in` uses it too). The proportional part
steered towards a difference that no longer exists, so it is dropped; the
server's pace as learnt is kept, as before. Both clients get it: the command
line's `Predicting` and the window client's `Flight` both call `hold`.

## Run 1 (570 to 590): not this, and not done

Run 1's held difference rose 357 to 378 at pace 1.10 after stall 2's 60-word
window, before the hand-over: the server still catching up after the stall
when the counted run began again. That is the measurement's - a run counted
from before the difference settled - and is its own plan item: a counted run
to begin only once the held difference has settled after a stall. Not
attempted here; no test yet builds a catch-up that outlasts the window.

## Verification

`a_client_taken_back_after_a_stall_flies_as_many_steps_as_the_server`
(`tests/unit/test_prediction.cpp`): on clocks the test sets, a server at 0.5
to 1.0 of real time in tenths; the client stopped 0.34 s at 7.4 s with the
first word after it 0, 60 or 169 steps low; handed to the AI at 8 s, taken
back at 14 s; the steps flown from the first word steered by after the
take-back to 20 s, against the server's, within the check's hundredth and
two. 18 cases, asserted.

- **Red** with `hold` keeping the pace: 6 of 18 out - 246 to 235 at 0.5
  (dips of 60 and 169), 313 to 307 at 0.6, 381 to 375 at 0.7; 451 to 446 at
  0.8 and 594 to 590 at 1.0 just inside. The six-states pacing test also
  went red: begun again at 0.7875, not the pace learnt.
- **Green** with the fix: every case within 3 steps (238 to 235 at worst).

The model flies more steps here, not fewer as macOS did: the sign is the
timing of the low sample's leaving the window against the hand-over. What
the test pins is the mechanism - the steering of a moment carried across a
take-back - not macOS's figure.

`a_client_paces_itself_by_its_words_before_and_after_its_clocks_difference_is_known_and_after_starting_again`
now asserts the pace begun again is the one learnt (it asserted the one
flown).

Run here, linux-debug: of the 38 tests nearest, 37 green and one skipped (it
asks OpenAI, and no key was given) - the impaired network
checks at 100 and 200 ms, take-over and take-back tests, servers behind
real time and held up, the machine's-stall tests, the window client's
hand-over). `compiles_clean_under_clang` green.

The six-states test is now seven: a prediction begun again before anything
was ever held (taken over, or let go as not finite, while joining) keeps the
rate `before_held` set - `learnt()` is 1.0 then, and `hold` changes the pace
only once something has been held. Seen red without that guard: 1.0, not 0.6.

The tripwire (`glideslope_cli selftest`) flies no prediction; its hash is
unmoved, 5b8493497b1073e2 as on main.

## Still not true

`Pacing::flown_in` limits the steered part to `steered_without_a_word_s` (or
`steered_looks` looks) per call, not since the last word: through a gap
without words while frames keep coming, each frame's call flies `pace_` in
full, not the integral the header promises. No effect on this fix, since
`hold` resets `pace_`; named, not fixed.
