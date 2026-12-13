# Pull-request tests over 500 s: the Cub's headwind corners, a lesson piece, and two multi-process tests

2026-12-13. Four pull-request tests measured over 500 s on Linux debug's
runners (whose speed runs 0.68 to 1.20 times) are brought under it: two
split into pieces that between them fly the same cases, two run their
server at twice real time with every check unchanged. Not ticked here; the
plan item is the main session's.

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

## Two multi-process tests at twice real time

Neither has a space to split: each is one flight, or one chain of flights.
Where the time went was the flight on the session's clock, flown at real
time - not startup and not a fixed wait.

- **The copilot's landing played back** (561 s):
  `a_players_copilot_asked_to_land_at_an_airport_nearby_answers_with_a_landing_the_server_flies_as_recorded`
  is one landing from 8 nm, at rest about 490 to 555 s in. Starting nearer
  would change the recorded question. Its server now runs at twice real time
  (`-DSERVER_PACE=2`, the server's `--test-pace 2`, which the lesson tests
  already run at 8). Locally: passed in 275 s, touched down at 165 ft/min,
  2.09 m right, stopped 605 m along, at rest 489 s in. The test asking a
  model now stays at real time.
- **Four players taking turns on final** (587 s):
  `four_players_joining_on_final_..._thirty_seconds_after_she_starts` is
  three landings one after another and a fourth player started behind them.
  It is the only run that flies the fourth place, which the coverage
  assertion in server_players_take_turns_on_final.cmake needs, so it cannot
  be split. Its server (run 0 only) now runs at twice real time. Locally:
  passed in 290 s; given at once, 150.9, 295.4 and 499.2 s on the session's
  clock, 202 to 371 m to spare at the gate, both touchdowns after the one
  ahead had left the runway.

At twice real time each predicting client reported one slip, the worst 18 to
41 m over the 160 updates after it and corrections under 5.4 m. Neither test
checks how well a client predicts, so no check is weaker. A slow runner that
cannot keep up with twice real time lets steps slip, and every event is on
the session's clock.

## Cost tables

All seven: each whole taken out, each piece added at its share of the
whole's figure, rounded up. The Cub's halves are half each, and the lesson
pieces 0.206 and 0.795 of their whole, from the local figures. The two paced
tests are at 0.55 of their figures (275 and 290 s locally, against 561 and
587). Each table has a dated header saying these are estimates. They stay
estimates until a green run measures them.

## What is owed

- The six figures above, measured on a green full run, each under 500 s on
  Linux debug.
