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
  at 107 m/s, within half a degree: 0.051. **Seen red** with the autopilot
  told left off: 0.612. The same test across 200 ms: 0.022, and 0.034 left
  off, so it is no witness of this.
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

**Not claimed.** What an autopilot is asked, its limits, a height captured
and a mixture's leaner are not told: no STOVL law sets them. In a unit
harness that joins her across 500 ms without telling her engines and flight
controls, some joins were still over half a degree off (0.77 to 1.32
jet-borne) with the autopilot told; the real client is told those, and was
0.054 off taken back jet-borne across the same trip (2026-12-08). Why the
harness differs was not found.
