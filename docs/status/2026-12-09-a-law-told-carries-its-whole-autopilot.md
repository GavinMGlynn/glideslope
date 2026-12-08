# A STOVL law told carries its whole wing-borne autopilot (2026-12-09)

**The item** (Phase 12c, found 2026-12-08): taken back as she begins to
convert across a 500 ms round trip, an F-35B's predicted pitch was 0.62 to
0.76 degree off the server's from the first words on, cause unknown.

**The cause.** Wing-borne, and converting forward, her STOVL law flies her
through an autopilot. `LAW_STATE` told only that autopilot's pitch integral;
the client engaged a fresh one on the law's last controls, which faded out an
offset of its own and seeded its other integrals again. Across 200 ms that
stayed within 0.05 degree taken back at 107.5 m/s; across 500 ms it did not.

**What changed. Protocol 31 (`1F`)**: servers and clients are updated
together. With a wing-borne autopilot, `LAW_STATE` carries all it carries
from step to step - 31 numbers and 11 flags - and is 621 bytes, where it was
371; jet-borne (371) and hovering (427) are as they were. The client puts
them on the autopilot it makes. `docs/TRANSPORT.md` names each in order.

**Verification.** linux-debug, the window client and a server through a relay.

The take-back across a 500 ms round trip, her worst predicted pitch off the
server's over 574 or 575 updates, the same programs with the autopilot put on
and left off:

| taken back under | left off | put on |
| --- | --- | --- |
| 109 m/s | 0.711 degree | 0.039 |
| 108 m/s | 0.118 | 0.039 |
| 107 m/s | 0.651 | 0.040 |

- `the_client_with_the_window_taking_back_its_f35b_converting_across_a_500_ms_round_trip_predicts_her_pitch`,
  within a quarter of a degree. Taken back once her law has been converting
  her for 1.5 s, her first input on time or 0.7, 1.4 or 3 s late: 0.051 to
  0.081, and **seen red** with the autopilot told left off, 0.509 to 0.904.
  21 more, up to 2.6 s late, with it: 0.035 to 0.096.
- The same test across 200 ms, at the same event and bound: 0.020, 25 steps
  flown on, its clocks 1 step from the law's. **Seen red** with none flown on:
  23 steps, over its 12. It is no witness of the autopilot (0.085 left off).
- `an_f35bs_law_made_again_from_what_is_told_of_it_gives_the_same_commands_step_for_step`:
  a law said, written, read and made again every half second, and stepped
  beside the first on the same aircraft for two: 10 begun wing-borne, 16
  converting, 19 after converting back, and 167,040 commands equal bit for
  bit. **Seen red** with the autopilot left off (43,560 apart) and with one
  number named twice (10,200).
- `every_number_and_flag_an_autopilot_carries_is_put_on_and_read_back_alone`:
  all 42. **Seen red** with one named twice.
- `a_law_states_every_number_is_read_exactly_or_refused` walks the new
  numbers and flags too. **Seen red** with a bit past the eleven let
  through, with an autopilot let fly her jet-borne, and with a most bank
  under nought let through - which the autopilot would clamp between a
  greater and a lesser (the review of #526).

**The test's first event was wrong** (draft run 48134022947, linux-debug 6/15).
It took her back under 107 m/s. She converts for 8 s, and how slow she gets in
them depends on when her law was made: on a slower start she passed 107 only
jet-borne, told at stage 2. Under 108 was no better: her law made 170 steps
later, she passed it some 6 s into the 8. The server now writes a file once her
law has been converting her for a time (`--test-converting-file`), and the
client takes her back on it (`--take-back-once`, for `--take-back-when-under`).
Both tests of a take-back converting use it.

**One flight in 75 was still wrong, and why is not known.** All were across
500 ms with the autopilot told, her first input up to 3 s late: 25 taken back
1.5 s into converting, as the test does, 41 at 0.3 to 2.5 s otherwise, and 9 one
to three seconds after she was under 108 m/s. None of the 25 was wrong. One - taken back 0.5 s into converting, her law made
at step 585 - was 1.954 degrees off, 0.270 m off at the median for the rest of
the flight; the others were within 0.10 degree and 0.004 m. The same settings
again gave 0.065, and 45 flights with both laws traced did not show it. It is an
open item in the plan.

**Not claimed.** What an autopilot is asked, its limits, a height captured
and a mixture's leaner are not told: no STOVL law sets them. In a unit
harness that joins her across 500 ms without telling her engines and flight
controls, some joins were still over half a degree off (0.77 to 1.32
jet-borne) with the autopilot told; the real client is told those, and was
0.054 off taken back jet-borne across the same trip (2026-12-08). Why the
harness differs was not found.
