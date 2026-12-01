### The window client begins her flaps where they are after a let-go and on joining again, 2026-12-02

**What was wrong.** Since #464 and #470 both clients ask her levers at a
take-over and a take-back and put her flaps where the server says, over
their travel. Two more ways a prediction begins again in the window client
asked nothing, and kept the flaps it had:

- **A prediction let go of, not finite** (`Flight::let_go_if_lost`) was
  begun again from the server's word with its own flaps - stood where it
  was lost, flown no further, while the server's ran on.
- **Joining again** after the server let it go kept the flight of the old
  session, its flaps run on by its own lever, and put it where the new
  session's aircraft is - a new one, her flaps where the session's start
  has them.

`glideslope_cli` already asked again at both (#460: a let-go asks its levers
again; joining again it runs a fresh stay, which asks them as at joining),
and begins a new aeroplane at the flaps told - the path
`cli_swaps_every_aircrafts_flaps.cmake` flies in every aircraft with flaps.

**What changed** (`src/frontend/client/online.cpp`):

- **Let go of**: `Online::notice_let_go` sees a let-go since last seen - by
  a word put right from, or a take-over's flying on - and begins her again
  as a take-back is: her levers asked, words skipped until one says them,
  and her prediction begun from that word with her flaps put where it says
  (`Flight::begin_flaps_at`). A word not finite is no start: while begun
  again, one is skipped and the next waited for, as `let_go_if_lost` waits.
  It says "let go of, her prediction's flaps begun at ...", as a take-back
  says "taken back, ...".
- **Joining again**: the update that gives it its aircraft asks her levers,
  unless it says them, and `Online::taken_over` no longer hands a joining
  again to the frame loop before they are said - as a take-over. It then
  says "joined again, her flaps told ...", as a take-over does.
- `glideslope --test-nan-words-for S`: the server's words heard not finite
  for S seconds, not half of one (`--test-nan-words-at`), so that her
  prediction stands long enough for an S.23's motor to have run on.

Nothing on the wire changes.

**Verification, networked: four tests, the window client in an S.23 and a
C172P, let go of and joining again**
(`client_swaps_flaps_moving.cmake`, `SWAP=let_go|again`), each lowering her
flap lever a second in as the take-back does, through a relay holding every
datagram 100 ms. Each must say where its prediction's flaps began, where
told, her lever and where they had been; had and told must differ by more
than 0.01, so that a client keeping its own is told otherwise; and begun
must be within 0.001 of told - nothing is flown on (bound: told less rate
times steps flown on, the steps 0, asserted for joining again).

- **Let go of**: the server's words on her heard not finite three seconds
  from five seconds in (S.23) or one second from two and a half (C172P).
  linux-debug, told / had / begun: S.23 0.1377 / 0.0862 / 0.1377; C172P
  0.7611 / 0.4944 / 0.7611.
- **Joining again**: stalled two seconds in, let go by the server
  (`--timeout 30`, the long one: the stall ends on the let-go, not a clock;
  at 3 s a debug build building an S.23 silently was let go before it was
  given her), joined again by itself, a command-line client keeping the
  server up. S.23 0.0056 / 0.3234 / 0.0056; C172P 0.0486 / 1.0000 / 0.0486 -
  the new aircraft's flaps just begun to run out on this client's lever.

**Two aircraft, for the two kinds of flap**: the path is one for every
aircraft; how her flaps are moved and put is a motor (the S.23) or a
kinematic in degrees (the C172P). The 737-300, 747-400, 787-8, A320, A380,
C182, Learjet 35A, Mosquito FB.VI and PA-28 are left out of the window
client for that reason, named in the test: each is put and kept at her
flaps in the unit tests and flown across a swap by `glideslope_cli`, whose
let-go and joining again begin a new aeroplane at the flaps told as its
swaps do.

**A let-go of its own making** (a finite word): `let_go_if_lost` begins her
at once from that word with the flaps she had, and she is begun again at
the word that says her levers - flown meanwhile, then put right. Left so.

**Seen red**, each linux-debug, the fix taken out - `notice_let_go` doing
nothing and joining again asking nothing: all four red, "the client did not
say where its prediction's flaps began" (no levers asked, so none told).
And with her levers asked but her flaps not put where they say: let go of,
S.23 told 0.1379, begun 0.0865, where it had stood; C172P told 0.7583, begun
0.4917; joined again, S.23 told 0.0063, begun 0.3234, the old flight's;
C172P told 0.0444, begun 1.0000 (with the 10 s timeout then; the
situation is the same at 30).

The census of joining-again tests (`one_client_session.cmake`) counts 26,
not 22. The timeouts census is 84 uses, 72 long and 12 short (the joining again's
server a long one). Ports 25025 to 25032.

**The selftest hash is unmoved**: nothing in `src/sim/` changed.

Windows: `tools/windows_build.sh windows-debug glideslope` built this branch with MSVC (under the Windows lock).
