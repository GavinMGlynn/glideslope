### Taken over, she keeps her STOVL selector and brakes, 2026-12-03

The Phase 12c item "Taken over, she is held on the player's brakes and STOVL
selector", found by #484 (docs/status/2026-12-02-after-a-take-over-the-stick-starts-at-her-levers.md).

**What was wrong.** Her levers (`WATCH`, frontend::levers_of) say neither
her brakes nor her STOVL mode selector, so taking an aircraft over the
server held her on the player's - the aircraft left's - and the window
client went on sending its own stick's.

- A player whose stick had the selector on - from an F-35B hovering, or
  selected and left - taking over a wing-borne F-35B converted her: no law
  flew her, and the selector on made one.
- A player from a Learjet taking over an F-35B hovering gave her a
  conventional selector. sim::Controller holds an aircraft taken over in
  STOVL mode until the selector moves from where it was at the take-over,
  so she hovered on - but with the selector at conventional flight, N (the
  person's conventional selector) did nothing until H had been pressed.
- Her brakes, until her person's first input, were the player's.

**What changed.** Nothing on the wire: her selector is worked out from what
both ends already have.

- `frontend::selector_of` (src/frontend/taken_over.hpp): her selector as her
  law says it - on while a law flies her lift system and was last asked to
  hover (or not yet asked, as sim::Controller::take_law begins one), off while
  it converts her back or none flies her: what the server holds her on,
  from the AI's law (sim::Controller::law_state). `frontend::selector_told`:
  her selector as her client is told it, the selector the server holds her
  on (`LAW_STATE`'s `selector_at_take_back`, sent the client taking her over
  whenever a law flies her, ahead of the update that gives her), or her
  law's where that is not said.
- `frontend::held_at_take_over`: what glideslope_server holds her on from the
  take-over to her person's first input - her levers (keep_held, as #484),
  her brakes as the controller flying her last applied them
  (`sim::Controller::applied`, new, an accessor), and her selector
  (selector_of). The supercharger, throttle offsets, cooling flaps and reverse
  are still the player's, as before: no aircraft that has them can be in a
  state they change that her levers do not show, and nothing found says
  otherwise.
- The window client, taken over, puts its stick's selector at
  `selector_told(taken->law)` beside its levers. **Its brakes are left the
  person's**: held, not latched, they are where the person's feet and keys
  have them (B held, or the toe-brake axes), and her first input carries
  those.
- The server says what it held her on and what the player's were, her
  selector and brakes until and in her person's first input, and, as her
  person goes, whether every input of theirs since found her in the mode she
  was taken over in. The window client says its stick's selector and hers as
  told. `glideslope --take-over-when-hovering` (a test hook): the take-over
  waits for the aircraft ridden in to have hovered three seconds on the
  session's clock (glideslope_cli's `--when-hovering`), and the shot for ten
  seconds of flight after the take-over.

**Verification.**

- `every_aircraft_taken_over_is_held_on_her_own_brakes_and_stovl_selector_and_stays_in_her_mode`
  (test_catalogue.cpp): each of the catalogue's 16 aircraft started at
  3,000 ft trimmed and flown by the AI a second - the F-35B three times: wing-borne,
  and in STOVL mode too heavy to hover and light enough - is taken over from a player whose selector is the other
  and whose brakes are full on, held a second on held_at_take_over, then
  flown five seconds on her client's first input (stick at her levers,
  selector as her law told says it, selector_told, brakes off). Held on her
  brakes and selector, and in her mode at every step: 18 cases, counted, the
  F-35B's three among them.
- `the_client_with_the_window_in_a_learjet_taking_over_an_ais_f35b_hovering_keeps_her_in_stovl_mode`
  (client_take_over_selector.cmake): the window client in a Learjet 35A on
  final ten miles out rides along in the server's AI F-35B, hovering over a
  vertical landing's point west of the airport, and takes her over three
  seconds into the hover, through a relay holding every datagram 100 ms.
  Built: the player's selector and brakes off; her hover law holds her
  brakes full on (sim::Hover). Must hold: the server held her on her
  selector, on, and her brakes, on; the client's stick put on, hers as
  told; her first input brought it on; every input of her person's since
  found her in STOVL mode - her law asking a hover - ten seconds and more.

**Figures, linux-debug.** The unit test: 18 cases of 16 aircraft (17 before the review), every one
held on her own brakes and selector and in her mode throughout. The
networked test: taken over at 172 s of the session, hovering (stage 3);
held on selector 1 and brakes 1, the player's 0 and 0; the stick's selector
0, put at 1; her first input brought 1; in STOVL mode 36.3 s, to her
person's going (149 s on the first run: the shot's other holds). 213 s; costed in tests/ci_costs (linux-debug, windows-debug), estimated.

**Seen red**, linux-debug, each reverted and green again:

- The unit test, held_at_take_over on the player's brakes and selector (as
  before): red on all 17 cases - "held on brakes 1 1 for hers 0 0", the
  F-35B in STOVL mode "held on selector 0", and the wing-borne F-35B "in
  STOVL mode 1 at step 0, taken over in 0": converted.
- The networked test, the client's selector left at its own: red, "the
  stick's selector was 0 and hers told 0"; the server said her first input
  brought 0 and that she left STOVL mode 1.9 s after the take-over -
  converting back.
- The networked test, the server holding her on the player's selector: red,
  "the server held her on selector 0, the player's, not hers".

**Limits, named.** A law converting her back, taken over, gives the
selector off; sim::Controller holds her selected until the selector moves
from where it was at the take-over, so her law asks the hover again - as
before this item; nothing here changes the controller. A 12c tail, and left
out of the unit test's space, named there.

**From the review (#488)**, one fix round:

- **Her client puts its selector where the server holds it**, not where
  her law says it. The law told (`LAW_STATE`) is written after the server
  has stepped her on the pilot's side, and an F-35B too heavy to hover
  flown so asks no hover: the client worked out off, its first input moved
  the selector from the on she was held at, and the hold ended - she
  converted back. The client now reads `selector_at_take_back`, which the
  wire already carries (sim::Controller::to_pilot's, the selector held),
  and works it out from her law only where that is not said
  (frontend::selector_told). The unit test now tells her law after the held
  second, as the server does, and has a third F-35B case, in STOVL mode too
  heavy to hover; her mode there is her controller's selection, not her
  law's ask. **Seen red** with selector_told working it out from her law:
  "F-35B in STOVL mode, too heavy to hover: her client's selector 0, held
  on 1" and out of STOVL mode the first step after. Green restored.
- The networked test's bound on its wait for the hover is fifteen minutes
  past the shot's tick, not five: more than twice a Windows debug run's
  whole estimated time.
- The server forgets her mode since a take-over when she is handed to the
  AI or taken back.

**The selftest hash**: `src/sim/` gains only `Controller::applied`, an accessor nothing the selftest flies calls: linux-debug `5b8493497b1073e2`, linux-release `a94a3d8df2f6923b`, as on main.

**On its train**: the server's own word on whether she left her mode was
still worked out from her law (`selector_of`), the rule the client gave up:
a heavy F-35B held selected would have been said out of her mode while held
in it. It now reads the selector held since the take-over while it is
(`frontend::selector_held`), as her client is told it. And the test's client
drops its `--connect-wait 120`: with `--after-ready` it tries its handshake
for 300 s since the train's other member (2026-12-03, the window client
after `--after-ready` waits for its handshake).
The train's full run 47057288504 found the test's server timeout uncounted:
`every_test_servers_silence_timeout_is_thirty_seconds_or_more_unless_the_test_is_about_the_silence`
stated 85 uses and 73 long ones, and the selector test's server, at 30 s,
is the 86th and 74th; the totals are raised with it.
