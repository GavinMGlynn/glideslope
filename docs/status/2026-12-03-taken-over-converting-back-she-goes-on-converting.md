### Taken over converting back, she goes on converting, 2026-12-03

The Phase 12c item "Taken over converting back, an F-35B is put back in the
hover", found by #488 (docs/status/2026-12-03-taken-over-she-keeps-her-stovl-selector-and-brakes.md),
whose limit it was.

**What was wrong.** Taken back or over in STOVL mode, sim::Controller holds
her until her selector moves from where it was (`selector_at_take_back`),
and while it was held she was *selected*, whatever the selector. Taken over
while the AI was converting her back - a plan of waypoints given her in
STOVL mode, flown wing-borne - she was held on her selector as her law said
it, off, and held selected all the same: her law asked the hover again, and
her client, told the same hold, held her there.

**What changed.**

- `sim::Controller::to_pilot` keeps, beside the selector held, whether she
  is selected while it is held (`selected_at_take_back`): as her law was
  last asked - a hover, or not yet asked, selected; converting back, not.
  fly_lift_system uses it in place of "selected". Taken back hovering on a
  conventional selector, she still hovers on until it moves, as before.
  Carried in PilotsLaws (a prediction's replay) and LawState (a client
  joining or taking her over).
- **Protocol 27 (`1B`)**: `LAW_STATE`'s flags byte gains `80`, held
  selected (only with `40`, the selector held), so that her client's
  prediction, made from the law told (Controller::take_law), holds her as
  the server does. TRANSPORT.md, and every test holding the version
  (test_protocol, test_runway_ground, server_gearstick.cmake, the document's
  client), move with it. Every bit of the flags byte is now a flag; the
  refusal of an unknown bit becomes the refusal of `80` without `40`.

**Verification.**

- `every_aircraft_taken_over_is_held_on_her_own_brakes_and_stovl_selector_and_stays_in_her_mode`
  (test_catalogue.cpp) gains a fourth F-35B case, built, not found: at her
  `vertical_landing` loading, on her selector until her fan's doors are
  fully open, then handed to the AI with a plan of two waypoints 20 and 40
  miles north, which it flies wing-borne, converting her back; a second
  later - checked: a law flies her, asked no hover, her doors part-way -
  she is taken over as the server does. Must: be held on selector 0, her
  client told 0, in her mode (out of STOVL mode) at every step, no hover
  asked at any step after the take-over, and her law let her go converted
  (doors shut) within three minutes. And in every case her client is told
  whether she is held selected as the server holds it. 19 cases, 16
  aircraft, the F-35B's four counted.
- `a_law_states_every_number_is_read_exactly_or_refused`: held selected
  reads back as written; `80` without `40` refused.

**Figures, linux-debug.** Converting back: conversion 1.000 at the take-over,
0.000 and let go 27 s after her first input, no hover asked.

**Seen red**, linux-debug, each reverted and green again:

- The controller held selected as before: "in STOVL mode 1 at step 0, taken
  over in 0", a hover asked, still held 185 s after, her doors open.
- `law_said` not telling the held selection: "F-35B in STOVL mode, too heavy
  to hover: told held selected 0, held 1", and the light hover alike.

**Limits, named.** A person taking back an F-35B the AI converts back while
her own selector is on: held, she goes on converting until the selector
moves (off and on again asks STOVL mode). Before, she was put back in the
hover; nothing tests the take-back case over the network.

**The selftest hash**: the c172p selftest takes no aircraft back in STOVL
mode: linux-debug `5b8493497b1073e2`, unmoved.
