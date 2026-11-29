### A lesson's loading is told to the player's client, 2026-11-29

**What was wrong.** A lesson begun on a server loads her at the weight its
figures were measured at (`sim::load_for_the_take_off`,
`load_for_the_approach`, `load_as_its_figures_were_measured`), but the
server cleared her loading's name and told no client: her `AIRCRAFT` was
sent again only when her number came to mean another aircraft. From the
hand-over on, her client predicted her at the loading she joined with.

**What changed.**

- The three loading functions return the name of the loading they loaded
  her at (the figure's, or the file's first, which a figure naming none is
  flown at), and `sim::Instructor::loading()` says the one the lesson put
  her at - set where she is put where the lesson begins, and again where
  she is put back for her own turn.
- The server makes it hers (`take_lesson_loading`): her loading name and
  loading, so that she also flies again after a wreck at the lesson's, at
  its tanks. It prints `aircraft N's lesson L loads her at the X loading,
  W lb`, and at the hand-over `... handed over at the X loading`.
- Each client's record of what it has introduced keeps the loading beside
  the id and the model, so an aircraft loaded otherwise has its `AIRCRAFT`
  sent again to every client. No byte on the wire changed, so no protocol
  version: `docs/TRANSPORT.md` says when it is sent again and what a client
  does with it, and `docs/THREATS.md` what asking lessons of different
  loadings in turn costs (eight small messages a second at most, the
  request rate's bound).
- The window client, told another loading for its own aeroplane
  (`Online::own_loading`, nothing while a take-over is still to be taken
  up), puts it on her where she is and begins her prediction again from
  there (`Flight::load`) - a held step's replay state carries the tanks it
  was flown at, and a replay would put the old ones back. It prints the
  weight she is predicted at, and the fuel burned since her flight began
  from the tanks the loading does not name; and at the hand-over the
  loading it predicts her at.

**From the review: the weight at the hand-over.** Both ends now say what
she weighs as she is handed over, and the server also says the fuel she
burned that her client was not told of. Holding the two against each other
found what the names alone had hidden:

- **The c172p was flown at 2,400 lb and predicted at 1,880.** The C172P,
  C182 and PA-28 figures each had one loading with no name. An empty name
  on the wire means "her model's own", so the server could not tell it,
  and her client stayed at the model's weight. All three are now named
  `gross`, as the J-3 Cub's already was: the weight their handbooks'
  figures are for.
- **A put-back loads her again under the same name.** The instructor now
  counts its loads (`Instructor::loads`) and keeps each tank as it loaded
  her (`tanks_at_load_lbs`). The server counts how many times it has loaded
  her (`loaded_times`), and each client's record of what it has introduced
  holds that count beside the definition, so every load sends her
  `AIRCRAFT` again. The server introduces again before it sends her client
  a `LESSON`, so the hand-over is heard after the loading. Her client
  counts the `AIRCRAFT`s naming her (`Session::introductions`) and loads
  her again at each. **This has not been seen red**: her client does not
  burn fuel while the instructor flies her, so its tanks already equal the
  refilled ones, and the server not re-sending at the put-back left the 28
  lessons of pieces 1 to 4 green. It is kept so that what the server
  counts as told is what it told.
- **The untold fuel is counted per tank** (`tanks_told_lbs`, `untold_lbs`).
  Every tank is counted from when she was given her client; at each load
  after, only the tanks the loading names. The S.23's `standard` loading
  names no tank, so the 12 lb or so she burns between joining and the
  lesson stays untold.

A lesson's loading that her server's figures do not name now clears her
loading's name, said so, rather than leaving the one she had.

**Not claimed: the fuel of a lesson begun in the air.** No message carries
a tank's contents. Her client does not predict her while the instructor
flies her, so for a lesson begun in the air - turns, stalls, climbs and
descents, flown on from where the demonstration left her - it hands her
over as heavy as when it was last told her loading, and the server lighter
by what the demonstration burned: measured on 2026-11-29, 154 lb for the
737-300's stalls, 200 for her turns, 574 for her climbs; 461 and 1,120 lb
for the B-2's turns and climbs; 112 lb for the Learjet's climbs, 340 for
the F-15C's. A tail in COMPLETION_PLAN.md. A lesson begun on the runway or
the approach is put back, and loaded again, at the hand-over, so there the
two agree.

**Verification.** `tests/cmake/client_every_lesson.cmake`, the seven
`every_lesson_from_N_by_sevens_...` pieces: after every hand-over, the
server's loading and her client's are the same name; where her client was
told it as the lesson began, it weighed her within 2 lb of what the server
says that loading weighs (the figures' own 1 lb and a pound for rounding),
once the fuel she burned from the tanks it does not name is added back.
**At the hand-over** both say what she weighs, and the server what she
burned that her client was not told of. Her client must weigh her as the
server does plus that, within 3 lb (a pound more for that figure's own
rounding). That fuel is nothing after a put-back; in the air it is the
demonstration's, which is the tail above, measured rather than assumed
nothing. Every lesson is told its loading now (each lesson's start loads
her again), and each piece asserts that every lesson it flew was. **That fuel is added back since the draft's first CI run**:
the S.23's `standard` loading names no tank, and a slow Ubuntu debug
runner had burned 2 and 3 lb of it before her lesson was asked (run
46255212879, `seaplane-circuit` 40,498 lb and
`seaplane-approach-and-landing` 40,497 lb against 40,500). Each piece asserts that every
lesson it flew was one of the two, and prints the counts; the seven pieces
cover the 42 lessons.

Linux debug, 2026-11-30, after the review, all seven pieces green: 42 of
42 lessons told her loading as they began and handed over with her client
at the server's loading and weight. The untold fuel is nothing on the
landplanes' take-offs, circuits and approaches, which are put back. On the
S.23's six lessons it is 24 to 184 lb, because her loading names no tank. In
the air it is 1 to 3 lb for the c172p, 28 to 112 for the Learjet, 100 to 340
for the F-15C, 154 to 574 for the 737-300, and 289 to 1,120 for the B-2.

**Seen to fail.** The server comparing only the id and the model again
(her `AIRCRAFT` not sent on a new loading): piece 1 red at its first
lesson, "the server flies her at the loading 'landing' and her client
predicts her at ''". The client's `Flight::load` not putting the loading
on her: piece 1 red, "airliner-approach-and-landing: her client weighs her
at 96538 lb at the landing loading" (114,000 lb). Both reverted. (The
second was seen before the burned fuel was added back; adding it back
loosens the check by exactly the fuel measured, 0 lb there.) **And the
hand-over weight check**, seen red three ways before it went green: on
every lesson begun in the air, before the untold fuel was counted (the
737-300's stalls, 113,846 lb on the server and 114,000 on her client); on
the c172p's, before her loading had a name (2,400 lb and 1,880); and on
the S.23's, while the untold fuel was counted from the lesson rather than
from her joining (40,475 lb plus 11 untold against 40,499).

**Not ticked.** The item stays open until her client is told her tanks'
contents: the hand-over check adds back the fuel no message tells her
client, and in a lesson begun in the air that is up to 1,120 lb. The
separate item first opened for it is folded back into this one, since
closing the loading while her weight is still that far out would tick
half of it.
