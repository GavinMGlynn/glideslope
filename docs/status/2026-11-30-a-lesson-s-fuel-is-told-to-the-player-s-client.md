### A lesson's fuel is told to the player's client, 2026-11-30

**What was missing.** #445 told her client the loading a lesson flies her
at, and no message carried a tank's contents. Her client does not predict
her while the instructor flies her, so a lesson begun in the air handed her
over as heavy as her client was last told her loading, and the server
lighter by what the demonstration burned: up to 1,120 lb (the B-2's
climbs). The hand-over check in `client_every_lesson.cmake` added that fuel
back.

**The wire** (protocol version 24, `18`; `docs/TRANSPORT.md`, `AIRCRAFT`).
After the loading's name, `AIRCRAFT` carries a `u8` count of tanks, at most
32, and an `f64` for each: the pounds it holds as the server writes the
message, in JSBSim's order. The reader refuses a NaN or an infinity (the
one `f64` check every message goes through), a tank below nought, more than
32, and fewer numbers than the count. The server sends `AIRCRAFT` again
whenever she is given back to a person, as well as when she is loaded
again: a lesson's hand-over, taken back from the AI, taken over
(`Aircraft::given_back_times`, counted with `loaded_times` in
`introduce`'s comparison; the tanks themselves are not compared, since
they change every step). Her own client hears it before the `LESSON` of
the hand-over, as before.

**The client** (`Flight::put_tanks`). Each time the server says her again,
and the first time it is heard for her flight (joined, joined late, taken
over, joined again) where they are not hers already, her client puts the
tanks on her after the loading, and begins its prediction again from there
if it was predicting, as `Flight::load` does: the steps it held were flown
at the old tanks. A count that is not her model's, or a tank holding more
than her model says it can, is the server's data: she keeps the tanks she
had, said so. `THREATS.md` says what a hostile server can still do with
them.

**From the review.** A loading is put on her only when its name changes. A
hand-back says her `AIRCRAFT` again, and the first draft took that as a
reload. It filled her tanks, printed "the server loads her at" falsely and
began her prediction again an extra time. A same-name put-back puts the
same pointmasses on her, and her tanks come as told. `glideslope_cli` now
puts the last tanks it was told on her each time its prediction begins. The
writer cuts at 32 tanks rather than wrapping the `u8`. The server says
"aircraft N given back to a person, HOW, at W lb" at each give-back, for the
tests.

**From train #454** (run 46356873878, red). Three tests still held version
23 there.
- `a_gearstick_client_is_refused_as_not_this_protocol` expected the refusal
  `474c4453170401`; it is now `...180401`.
- `an_envelope_that_is_wrong_is_refused_with_the_reason_it_is_wrong` now
  checks for version `18`, with `17` refused by name.
- `prediction_interpolation_and_the_player_limit_hold_at_*` counted three
  `AIRCRAFT` tellings. It now counts four, of three aircraft: the predicting
  client's own is told again at its take-back, with her tanks, as
  TRANSPORT.md says.

Each was seen red on that run and is green here. The full linux-debug suite
was run after.

**Not claimed.** The tanks are said only when she is introduced, loaded or
given back, not as she flies; between those her client burns fuel itself.
`glideslope_cli` told tanks again while it predicts goes on as it was until
its next prediction begins. The take-over check proves her tanks are told,
but not their weight against the server's: that test's server output goes
down a pipe unread. The weight is held after a take-back and after every
lesson's hand-over. The server's `tanks_told_lbs`/`untold_lbs` are now `tanks_loaded_lbs`
and `burned_since_loaded_lbs`: still printed at the hand-over, for a test
to report, and no longer added back anywhere.

**Verification.**
- `tests/cmake/client_every_lesson.cmake`, the seven
  `every_lesson_from_N_by_sevens_...` pieces: after every hand-over her
  client weighs her as the server does, within 3 lb, with nothing added
  back. Linux debug, 2026-11-30, all seven green: 42 of 42 lessons handed
  over with her client at the server's weight to the pound (0 lb off on
  every one). The fuel the server burned since the lesson last loaded her,
  now told rather than added back: 0 lb on the put-back take-offs, circuits
  and approaches; 1 to 3 lb for the c172p, 18 to 60 for the Mosquito, 24 to
  184 for the S.23, 28 to 112 for the Learjet, 100 to 340 for the F-15C, 154
  to 574 for the 737-300, and 289 to 1,120 for the B-2.
- `every_floating_point_field_of_every_message_refuses_a_nan_and_an_infinity`
  walks the tank too: forty fields, 240 refused, 179 read, 21 out of range.
  `every_refusal_the_document_names_for_an_aircrafts_tanks_is_refused`
  builds each refusal past the writer (33 tanks, a tank below nought first
  or last, a count one more than follows) and reads every edge (none, 32,
  negative nought, the largest number). The round trip, the
  filled-to-limits (32 tanks), the document's limits ("at most 32 tanks")
  and the fuzz seed carry tanks. `the_protocol_version_moves_with_the_collision_ground`
  holds version 24 and the doc client's `0x18`.
- **Seen red**, each a deliberate bug, reverted after:
  - The add-back removed from the test first, with her client not putting
    the tanks on (`put_tanks`' call switched off): piece 2 red at
    `bomber-climb-and-descent`, "the server weighs her at 176040 lb (1120
    lb burned since the lesson loaded her), and her client at 177160 lb,
    1120 lb off". With it on, 176,040 on both.
  - From the review, each caught by a check added for it.
    - The client loading her again whenever she was said again. The new
      "loaded once" check in `client_every_lesson.cmake` went red at
      `airliner-circuit`: "her client put a loading on her 2 times, not
      once".
    - The server not saying her again at a take-back. The new check in
      `client_hands_over.cmake` went red: "taken back, her client was not
      told her tanks". It first passed with the bug in, on the line said as
      she joined, so it now reads only what follows her hand to the AI.
      Green: 1,880 lb on both.
    - The writer's cut removed:
      `an_aircraft_written_with_more_tanks_than_a_reader_takes_reads_back_as_the_first_32`
      went red at "33 tanks written read back".
    - The take-over check
      (`the_client_with_the_window_takes_over_the_ai_aircraft_it_rides_along_in`)
      requires a tanks line after the take-over. Its prediction begun again
      is held to that test's 2.5 m bounds; the take-back's to
      `client_hands_over`'s 5 m step at a switch.
  - The reader's "below nought" refusal removed: the NaN walker red at the
    tank's most negative double, and the refusals test red at "a first tank
    of -1 lb".
