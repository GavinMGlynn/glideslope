### An F-35B joined on her key is told her brakes and selector, 2026-12-15

Phase 12a, "A client joining an F-35B on her key is told her brakes and her
held selector". The tail from the review of #544
(docs/status/2026-12-14-the-f35b-lost-join-flew-her-law-on-a-stick-of-its-own.md).

**What is still not true first.**
- **Only the command-line client flies them.** The windowed client is told
  them too, but its join on her key under her law builds no held controls
  of its own (`taken->again`), and no windowed test joins an F-35B on her
  key under load: that is the tail added beside this item, "The windowed
  client joining an F-35B on her key flies the brakes and selector it is
  told".
- **Without a law the new fields are told and not flown.** The
  command-line client flies `GIVEN_STATE`'s levers only when begun on a
  law, as before.

**A wire change: protocol 36 (`24`).** `GIVEN_STATE`'s bytes have nothing
spare to carry them. Its levers are `WATCH`'s 28 bytes, every one a field,
and only the gear, speedbrake and held-trim slots have a meaning for
`-32768`. Her flight-control values are her model's channels, not the
pilot's input. So the first part now carries three more 16-bit fractions
after her levers: her left brake, her right brake and her STOVL selector,
each `held`'s. That is what the server holds her on until her client's
first input. They are told for every aircraft. The first part is 124 bytes
more than a part's 18, where it was 118. The seven places the version
lives were moved together (protocol.hpp, TRANSPORT.md's list, envelope and
`REFUSAL`, the document client, test_protocol, test_runway_ground, and the
gearstick test's lower-case hex).

**Why it mattered.** Joined on her key, the server holds her on the last
input of the client before. The command-line client flew its steps before
its first input on `GIVEN_STATE`'s levers (#544), but on brakes off,
because the levers do not say them. It also worked out her selector from
`LAW_STATE` (`frontend::selector_told`), not from what the server holds.

**The change.**
- The server tells `held`'s brakes and selector (`Fleet::held_of`). It
  prints them after the levers it says it holds her on.
- The command-line client puts them in the controls it flies until its
  first input (`held_on_law_`), and prints them after the flown levers.
- server_stovl_join.cmake's lever-by-lever check now compares brakes and
  selector too, in every scene.
- **Two new scenes, built**: `braked`, and `heavy` (below, under "Seen
  red").
- `braked`: A, 2,100 inputs after selecting,
  puts her selector off and her brakes on, the left at 0.8 and the right
  at 0.6 (`--stovl-off-braked-at`). Her law converts her back from
  jet-borne. A leaves without a word once the server has applied that
  input (`--leave-once-off-braked`). B joins on her key while her law still
  flies her. The test requires the server to say it holds her on
  `left_brake 0.8000 right_brake 0.6000 selector 0.0000`, requires a law
  told and not wing-borne, and requires B's flown controls to equal the
  server's held ones. The pitch and distance bounds are the join scene's.
  Test:
  `a_client_joining_an_f35b_on_her_key_braked_with_her_selector_off_flies_the_brakes_and_selector_the_server_holds`.

**Seen red.** The client half was reverted: brakes off, and the selector
from `LAW_STATE` (`selector_told`), as on main. The new scene failed at
once: "B flew her until its first input on ... left_brake 0.0000
right_brake 0.0000 selector 0.0000 where the server held her on ...
left_brake 0.8000 right_brake 0.6000 selector 0.0000". The revert was then
undone, and the scene passed.
- **The braked scene shows only the brakes red.** With her selector off,
  her law's last ask is wing-borne, so `selector_told` also gives 0, and
  the selector agreed even before the fix.
- **So the selector has a scene of its own, `heavy`** (from the review of
  #546). A flies her at her model's own loading, too heavy to hover. Her
  law holds her wing-borne and asks no hover while her selector is held
  on. 600 inputs after selecting, A puts her brakes on with the selector
  left on (`--stovl-braked-at`) and leaves once the server has that input.
  B joins on her key at the same loading. Test:
  `a_client_joining_an_f35b_on_her_key_too_heavy_to_hover_flies_the_selector_the_server_holds_not_her_laws`.
  - **Red** with the client's selector reverted to `selector_told`: "B flew
    her ... left_brake 0.8000 right_brake 0.6000 selector 0.0000 where the
    server held her on ... selector 1.0000".
  - **Green** with it restored: B was given her in stage 0, wing-borne
    under her law. It flew 27 steps on `selector 1.0000` and the held
    brakes. Pitch was within 0.006 degrees; the median 0 mm, the 95th
    percentile 1 mm and the worst 5 mm over 750 updates. The scene took
    63 s.

**Verification** (Linux debug, no display, under the heavy lock).
- The heavy scene: green, figures above.
- The braked scene: green. B began on her law in stage 2, jet-borne. A
  had left once the server applied her selector off, her law still flying
  her. It flew 27 steps before its first input on `left_brake 0.8000
  right_brake 0.6000 selector 0.0000`, the server's held values. Pitch was
  within 0.019 degrees; the median 0 mm, the 95th percentile 3 mm and the
  worst 6 mm over 750 updates.
- 96 nearby tests, all green; one OpenAI test was skipped with no key.
  They cover:
  - the join, lost-datagram and windowed mid-bank join scenes;
  - every flaps take-over, take-back and join-again test, window and
    command-line, the C172P ones among them;
  - the STOVL and Learjet take-over and take-back scenes;
  - the given-state unit tests (the fixed value in all 17 slots: 14
    refused, 3 read);
  - the transport document, protocol version, envelope, gearstick and
    document-client tests;
  - the port, shard and nightly list checks;
  - `compiles_clean_under_clang` (all three thirds).
- The message-limit, seed-corpus and over-the-wire given-state unit tests:
  green.
- After the heavy scene was added: the four join scenes, the windowed
  join, every shard check, the transport-document tests, the C172P flaps
  take-over and `compiles_clean_under_clang`, all green. The port check
  found the first three ports tried taken by other tests' derived ports,
  and the scene moved to 25000, a pair no test claims; the port check was
  then re-run green.
