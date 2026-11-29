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

**Not claimed.** No message carries a tank's contents. For a lesson begun
in the air, the fuel the server burned between loading her and telling her
client is not told: her client loads that loading's tanks full, as a
take-over of an aircraft long flying always has. A lesson begun on the
runway or the approach is put back, and loaded again, at the hand-over, so
there both start full. An empty loading after a named one would undo
nothing on a client (a loading sets only what it names); the server never
sends one so.

**Verification.** `tests/cmake/client_every_lesson.cmake`, the seven
`every_lesson_from_N_by_sevens_...` pieces: after every hand-over, the
server's loading and her client's are the same name; where her client was
told it, it weighs her within 2 lb of what the server says that loading
weighs (the figures' own 1 lb and a pound for rounding), once the fuel she
burned from the tanks it does not name is added back; otherwise her flight
began at it. **That fuel is added back since the draft's first CI run**:
the S.23's `standard` loading names no tank, and a slow Ubuntu debug
runner had burned 2 and 3 lb of it before her lesson was asked (run
46255212879, `seaplane-circuit` 40,498 lb and
`seaplane-approach-and-landing` 40,497 lb against 40,500). Each piece asserts that every
lesson it flew was one of the two, and prints the counts; the seven pieces
cover the 42 lessons.

Linux debug, 2026-11-29, all seven pieces green (1,218 s with `-j4`):
42 of 42 lessons handed over with her client predicting her at the
server's loading - 36 told it at the lesson's start, each weighing her as
the figures' loading weighs (the 737-300's `landing`, 114,000 lb; the
B-2's `light`, 177,160 lb; the S.23's `standard`, 40,500 lb, ...), 35 of
them with nothing burned from unnamed tanks and one with 1 lb, and 6 at
it already from joining (each piece's one lesson whose loading is the one
she joined at).

**Seen to fail.** The server comparing only the id and the model again
(her `AIRCRAFT` not sent on a new loading): piece 1 red at its first
lesson, "the server flies her at the loading 'landing' and her client
predicts her at ''". The client's `Flight::load` not putting the loading
on her: piece 1 red, "airliner-approach-and-landing: her client weighs her
at 96538 lb at the landing loading" (114,000 lb). Both reverted. (The
second was seen before the burned fuel was added back; adding it back
loosens the check by exactly the fuel measured, 0 lb there.)
