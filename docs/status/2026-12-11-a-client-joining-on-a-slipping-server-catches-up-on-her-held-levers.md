### A client joining on a server letting steps slip catches up on her held levers, 2026-12-11

**What was wrong.** Nightly 48743418200, shard 4 of 12:
`a_client_joining_a_short_s23_with_her_flaps_out_begins_her_prediction_with_them_out_and_keeps_them_out`
passed four runs and failed the fifth - begun at 1.0000, told 1.0000, and
then 0.9973 to 0.9973 over 415 updates. It had not failed on any nightly
before (checked back to 2026-11-28).

`glideslope_cli` (`--predict --from-held`) sends nothing until its
prediction begins, but keeps the steps its clock has passed meanwhile
(`keep_unflown`), each on the stick it has - untouched, flaps up. When the
word that begins her is fewer steps on from her joining than this client's
clock (`steps_into_input` against the steps kept), the prediction begins by
flying the difference. Locally the server's word is ~280 steps *ahead* (it
catches up the steps it owes after the join), so nothing is caught up; a
loaded server lets owed steps slip, and then her prediction caught up steps
on the untouched stick. Every one of them was before her first input, which
the server flies on the levers it holds her on. Flown flaps up, the S.23's
motor wound her flaps in for as long - about 0.00009 a step - and once the
held lever came back her flap selector's 0.01 dead band left them there, put
right word after word from her own held steps: 0.0027, about 30 steps, on
the night.

**What changed.** `Predicting::flown_on`: a step of input 0 - none sent
yet - is flown on what the server holds her on (`held_or`, where it has
said her levers), both in the steps her prediction begins by catching up and
in `advance`. As the send path already did for input 0.

**Verification.**

- **New**, `a_client_joining_a_short_s23_with_her_flaps_out_on_a_server_letting_steps_slip_catches_up_on_her_held_levers_and_keeps_them_out`:
  the same script with `-DSLIPPING=1` - the server lets steps slip
  (`--test-slip 0.5 200`), and the client stays 40 s of the session's clock
  (slips run it on, so 20 held half the words). **Built, not hoped for**: it
  fails unless her prediction began by catching up at least 12 steps (a
  tenth of a second, more than her motor needs to wind her flaps past the
  thousandth allowed). **Seen red** with `flown_on` returning the stick as
  before, linux-debug: 136 steps caught up, her flaps 0.9879 to 0.9901 over
  355 updates (and 0.9880 and 0.9862 in two earlier runs). Green with it,
  three runs of three: 136 or 137 steps caught up, 1.0000 to 1.0000 over
  373 to 439 updates. With `--test-slip 1 100` it caught up none, and the built
  check failed it rather than passing.
- The existing test unchanged in what it runs, and now also says the steps
  caught up (0 locally): passes, 1.0000 to 1.0000 over 453 updates.

**Not covered**: the window client. Its join was not examined for the same
catch-up here; nothing in it is changed.

**Its CI cost** is in `tests/ci_costs/`: 141 s on linux-debug and 138 s on
windows-debug, measured on run 48780399799 (shards that finished before it was cancelled); the other presets' estimated
from the unslipped test's figures, scaled as windows-debug's are.
