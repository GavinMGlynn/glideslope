# A message's limit counts its sealing

**What was asked.** `most_message_bytes` said a message body may be 1,218
bytes: the 1,232-byte datagram less the envelope (6) and the reliable header
(8). Every reliable message is also sealed (a sequence number of 8 and a tag
of 16) and carries the inside byte saying it is a reliable message (1), so
its body has room for 1,193. A message the limits test passed could be
refused by the socket and sent again for ever, which is what happened to an
S.23's given state (2026-12-05-taken-over-her-prediction-begins-from-her-engines-and-flight-controls.md).

**What now works.**

- `most_message_bytes` is 1,193 (`src/net/messages.hpp`), and
  `src/net/messages.cpp` holds it with a `static_assert` to
  `platform::largest_datagram - envelope_size - sealing_overhead -
  sizeof(Inside) - reliable_header_size`, each from where it is defined. The
  header itself includes only the standard library and the handshake's keys,
  so the sum is written there as figures and checked in the .cpp.
- `every_message_filled_to_its_limits_fits_in_one_datagram`
  (tests/unit/test_messages.cpp) now also puts each message, at its limits,
  through what the session does to a reliable body (`net/session.cpp`): the
  reliable layer, the inside byte, a `Sealer`, and the `SEALED` envelope.
  The whole datagram is held to `platform::largest_datagram`.
- THREATS.md, TRANSPORT.md and `state.hpp` say 1,193, and THREATS.md's
  message sizes are corrected to what the test prints now.

**Verification.** linux-debug, here. The test prints every message's body
against 1,193. The largest is `WEATHER_ALOFT` at 1,094, a sealed datagram of
1,133 bytes. Then `WEATHER` 1,088, `RUNWAY_CONDITIONS` 1,077, `LESSON`
1,044, the given state's parts 1,019 and under, and `COPILOT_ROUTE` 1,011.
The forecast this project fetches is 878.

Seen red, twice, each reverted:

- With the old limit (6 + 8) and the given state's part allowed 1,210
  bytes, the bug as it was: "given_state at its limits, sealed, is a
  datagram of 1242 bytes, more than the 1232 the socket sends". The body
  check alone passed it at 1,203 of 1,218.
- With the old limit and the `static_assert` in place, `messages.cpp` does
  not compile: "most_message_bytes is what a sealed reliable datagram leaves
  for its body".

No message's limit had to change: each already fitted 1,193. The state hash
does not move, since no message is written differently.
