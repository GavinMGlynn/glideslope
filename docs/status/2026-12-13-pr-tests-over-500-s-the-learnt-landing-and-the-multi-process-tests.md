# Pull-request tests over 500 s: the Cub's headwind corners and a lesson piece in two; two multi-process tests whole

2026-12-13. Four pull-request tests measured over 500 s on Linux debug's
runners (whose speed runs 0.68 to 1.20 times). Two are split into pieces
that between them fly the same cases. The other two have no honest split,
and stay whole, under 600 s. Not ticked here; the plan item is the main
session's.

## The J-3 Cub's learnt landing in the most headwind, in halves (512 s)

`the_j3cubs_learnt_landing_..._from_every_corner_of_its_gate_in_the_most_headwind`
flew the gate's 32 corners. Corner bit 4 is her speed, so it is now two
tests, `..._from_every_slow_corner_...` (corners 0 to 15) and
`..._from_every_fast_corner_...` (16 to 31), the same 32 landings and the
same checks. The corner helper takes a range of corners (`Corners`, all 32
unless told) and asserts it flew every corner it was given.
**Coverage, asserted** in
`the_j3cubs_corner_landings_are_flown_in_every_one_of_the_nine_winds`: of
the 32 corners, stated there, each is in exactly one half, and in the half
its speed names. The other eight winds, and the C172P's, C182's and PA-28's
nine (161 to 289 s on Linux debug), are unchanged.

Locally, linux-debug, four at once: slow 79.6 s, fast 78.8 s.
**Seen red:** the fast half begun at 17: "corner 16 is in one half"; reverted.

## The lesson piece from 11, in two (558 s)

`every_twenty_first_lesson_from_11_...` held the bomber's take-off (11) and
the flying boat's circuit (32). The pieces are now listed once in
tests/CMakeLists.txt as FROM/EVERY (`GLIDESLOPE_LESSON_PIECES`): twenty of
every twenty-first lesson as before, and `every_forty_second_lesson_from_11_...`
and `..._from_32_...`, one lesson each, on port 25057 for the new one.
client_every_lesson.cmake already asserts each piece flew every lesson its
FROM and EVERY hold. **Coverage, asserted** by a new test,
`the_lesson_pieces_between_them_fly_every_lesson_once`
(tests/cmake/lesson_pieces_cover.cmake): the space is the list
`glideslope_cli lessons` prints (42), each lesson in exactly one piece.

Locally: from 11, 37.6 s; from 32, 145.5 s; the coverage test 2 s.
**Seen red:** run with the piece 31/42 dropped, "41 of the 42 lessons in one
piece each: lesson 32 in 0 pieces"; with 10/21 kept beside the two new
pieces, "lesson 11 in 2 pieces; lesson 32 in 2 pieces".

## Two multi-process tests left whole (587 and 561 s)

In both, the time goes on flying at real time on the session's clock, not
on startup or a fixed wait. A server run ahead of real time (`--test-pace`)
was tried and taken back after review. A predicting client paces itself at
most 2.0 times real time (sim::Pacing::fastest), so with a server at twice
real time the clients sit at their ceiling. They then no longer fly as a
window client does.

- **Four players taking turns on final** (587 s on Linux debug):
  `four_players_joining_on_final_..._thirty_seconds_after_she_starts` is
  the only run of the nine that flies the fourth place, and the only one
  where the J-3 Cub follows. server_players_take_turns_on_final.cmake asserts
  both. A player is let on only when the one ahead has landed or is 3 miles
  on. Each starts about 2.3 miles out, so that is always her landing. The
  fourth place is therefore three landings one after another. Locally they
  let the next on at 150.9, 295.4 and 499.2 s on the session's clock. A
  shorter run cannot fly the fourth place, and cutting the run in two would
  lose it. Places 2 and 3 are flown in other runs too, so nothing smaller
  would hold every place. Whole.
- **The copilot's landing played back** (561 s):
  `a_players_copilot_asked_to_land_at_an_airport_nearby_answers_with_a_landing_the_server_flies_as_recorded`
  is one question, one recorded answer and one landing from 8 nm. It is at
  rest about 490 to 555 s in, and its client already leaves on that event.
  There is no space to split. Starting nearer would change the question the
  recording answers. Whole.

## Cost tables

All seven: each whole taken out, each piece added at its share of the
whole's figure, rounded up. The Cub's halves are half each, and the lesson
pieces 0.206 and 0.795 of their whole, from the local figures. The new
coverage test is added at 2 s, as measured. Each table has a dated header saying these are estimates. They stay
estimates until a green run measures them.

## What is owed

- The four pieces' figures, measured on a green full run, each under 500 s on
  Linux debug.
- The two whole tests, 587 and 561 s, stay over 500 and under 600 on Linux
  debug's runners, with no honest split.
