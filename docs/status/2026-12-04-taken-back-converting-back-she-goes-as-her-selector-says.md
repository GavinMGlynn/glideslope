### Taken back converting back, she goes as her selector says, 2026-12-04

The Phase 12c item "Taken back converting back with her selector on, an
F-35B waits for the selector to move", the limit named by #496
(docs/status/2026-12-03-taken-over-converting-back-she-goes-on-converting.md).

**What was wrong.** Two things.

- `sim::Controller::to_pilot` held her, in STOVL mode, on her selector as it
  was at the take-back, and selected as her law was last asked. Taken back
  while the AI converted her back, her person's selector on, she was held
  converting until it moved off and on again.
- The server ignores a person's inputs while the AI flies her aircraft, so
  the selector it took her back on was the one from before the hand-over: a
  selector put off since was taken back on.

**What changed.**

- `to_pilot`: her pilot's selector on, she is held selected - her law asks
  the hover. Off, as before: held as her law was last asked, hovering on
  until it moves, converting back on to wing-borne flight. Server and
  prediction alike: both run this controller, and her client is told the
  hold in `LAW_STATE` (flags `40` and `80`, protocol 27, unchanged).
- The server keeps the STOVL selector of the newest input heard while the AI
  flies a person's aircraft with a lift system - nothing else of it, and
  flies none of it - and takes her back on it. Her levers are still caught
  up from the AI's at a hand's pace to whatever input arrives; the selector
  is a switch whose value at the take-back step decides the hold.
- The server says, taken back while a law flies her, her selector and what
  her law last asked, and then what the law did first since: asked a hover,
  or let her go converted. glideslope_cli gains `--when-converting-back`
  (take back once the AI, a law still flying her, is gathering speed 10 m/s
  past the least since the hand-over), `--selector-off-once-handed-over` and
  `--until-law-decided`, and says what its prediction's law did since the
  law told.

**Verification.** server_stovl_take_over.cmake gains two scenes, two tests:
`a_client_taking_back_its_f35b_converting_back_with_her_selector_on_is_put_in_the_hover_and_predicts_it`
and `..._with_her_selector_off_is_let_go_converted_and_predicts_it`. A
client predicting its F-35B through a 100 ms relay hands her to the AI
converted and slowing, sends a route at 155 s that the AI converts her back
to fly, and takes her back while it does, its selector on, or put off at
the hand-over. Must: the server says she was taken back on that selector,
her law last asked wing-borne flight (the situation built); on, her law
asked a hover; off, she was let go converted; her client told the law with
that selector and selection, and its prediction doing the same; and the
take-back tests' prediction bounds.

**Figures, linux-debug.** Selector on: taken back converting back (law
stage 2 or so, jet-borne, gathering speed), a hover asked on the step of
the take-back; predicted pitch within 0.027 degree, median 7 mm, worst
0.259 m over 750 updates. Selector off: let go converted 60.6 s after
(her prediction alike); her place within 0.037 m (median 17 mm) over 1,482
updates, but her pitch 0.933 degree off the server's 8 s before the
let-go. The test holds that scene's pitch to 1.5 degrees and the rest to
half a degree; the 0.93 is a Phase 12c tail. The 1.5 rests on this one linux-debug
run; the full CI run holds every platform's build to it, and a platform
over it fails there with its figure.

**From the review**: the selector kept while the AI flies her, and the time
since her take-back, are now cleared only once hands change (and when a
lesson's end hands her to the AI), so a hand-over asked again while the AI
already flies her keeps the selector heard since.

**Seen red**, linux-debug, each reverted and green again:

- `to_pilot` as before (selected as last asked): selector on - the server
  never said a hover asked; told "held on selector 1, not selected", her
  prediction converting.
- The server not keeping the selector while the AI flies (run with the
  first revert too): selector off - "taken back on selector 1", not 0.

**Limits, named.** Taken back mid-way converting back, her predicted pitch
is up to 0.933 degree off (a tail). The selector is the only part of an input kept while the
AI flies her. Taken over (not back), she is held on her selector as her law
says it, as #496 left it.

**The selftest hash**: the c172p selftest takes no aircraft back in STOVL
mode: linux-debug `5b8493497b1073e2`, unmoved.
