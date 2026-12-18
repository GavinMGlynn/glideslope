### A lesson is built off the server's step loop, 2026-12-18

Phase 12a tail, "A lesson begun stalls the server's step loop". Closed.

**What it was.** `ASK_LESSON` was answered on the server's step thread, all
of it at once: where the lesson is taught found there (`lesson_runway`; a
flying boat's `sim::water_lane` reads the collision ground out to eight
miles each way, 91 to 205 ms with its tiles cold), then the instructor
built on her aircraft, and a flying boat settled afloat inside its making,
3,600 of her steps in one of the server's. The loop stood 1.6 s in a debug
build, every aircraft with it - and the same again at the hand-over, where
a flying boat put back on the water for her own turn settled again.

**Now.**

- **Where it is taught is found on a thread of its own**
  (`LessonPlaces`, frontend/server/main.cpp), over a collision ground of its
  own: its own `Dem` and `DownloadedTiles` over the same pinned tiles in the
  same cache, so the same ground, and never the server's, which is not
  thread-safe. One place at a time; each a future the step loop polls before
  each step (`Fleet::begin_lessons_found`) and never waits for. No JSBSim
  instance and nothing the step thread uses is touched by it: it reads
  where she was when asked, and returns a runway.
- **The lesson is begun on the first step after it is found**, on the step
  thread, as before: the instructor wraps her aircraft and controller there.
  **Every figure its beginning reads is read with the place**
  (`sim::read_lesson_figures`, handed to the owner's constructor): read on
  the step thread they were 9 ms of a debug step's 8.3 (her figures file
  parsed six times, the catalogue twice, and 160 ms for the first
  approach speeds a process asks). And `sim::read_published_figures`
  keeps each file it has read, by path, size and time written, handing out
  a copy while the file is unchanged, behind one lock - any thread may ask.
  Anything that would end a lesson begun - another asked, her person gone or
  taking her back, a wreck - drops one asked and not yet begun, and her
  client is told `ended` with why; a find that comes back for one dropped is
  let go.
- **A flying boat settles afloat in the server's steps**
  (`sim::Instructor`'s owner constructor): the lesson is `settling` for 30 s
  of her flight at idle, flown and stepped by the server like any step,
  nothing judged, and the demonstration's controller made after it as
  before; at the put-back for her own turn, 30 s more at idle before the
  hand-over. The constructor that owns its aircraft (the command line's,
  the unit tests') settles inside itself as before.

**How the lesson's start is delayed, and what the client sees.** The
lesson begins when its place is found: the step after, cold about 0.1 to
0.2 s of the machine's clock, warm about a millisecond; meanwhile she flies
on as she was and her client is told nothing. A flying boat's then begins
`settling` (her client's lesson screen says the instructor is settling her)
for 30 s of the session's clock, which before was folded into one long step
- so her demonstration begins 30 s later than it did by the session's clock
and about as much earlier by the wall's, and no other aircraft waits for
it. At her hand-over the same 30 s, the instructor still having her and
nothing new told, before `handed over`.

**Verification.**

- `a_lesson_asked_for_the_flying_boat_costs_the_servers_step_loop_under_one_step`
  (tests/cmake/server_lesson_off_step_loop.cmake): a server with a player in
  the S.23 off Sydney, who asks for the seaplane take-off two seconds in
  (`glideslope_cli connect --ask-lesson-at`). The server says what the
  asking and the beginning each cost its step loop on the machine's clock,
  and both must be under one step, 8.333 ms; and, whatever the clock, that
  it flew steps while the place was found; that she is taught on water; and
  that her client was told settling, then demonstrating. **Seen red** on
  main's server with only the asking's cost said: its asking cost the step
  loop 2,988.914 ms. Green after on a local linux-debug: asking 0.173 ms,
  beginning 4.817 ms (JSBSim starting her where the lesson begins is most
  of it), the place found in 0.099 s with 95 steps flown meanwhile. Before
  the figures were read ahead the beginning was 15.636 ms, red.
- `a_flying_boat_given_to_an_owners_instructor_settles_afloat_in_its_steps`
  (unit): no step flown in the making, 3,600 at idle flown through `fly`
  and `stepped` while `settling`, and the demonstration's first step leaves
  her where the other constructor's settling and first step do, to the bit;
  3,600 more from the demonstration's end to the hand-over.

**Its margin.** The beginning's 4.8 ms is a debug build's on this machine
against 8.3; a CI runner slower by more than 1.7 times would turn it red,
and that would be this test's next fix, not a flake to re-run.

**Not changed.** The selftest hash: the command line's instructor settles
as it did. A lesson begun in the air, or on an approach, still trims on the
step thread as it begins and at its put-back; measured for the S.23 only.
