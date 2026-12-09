# 2026-12-09: a speed capture one end alone took up is put right

**What now works.** A converting F-35B whose autopilot decided one way on the
server and the other on her player's machine is put right by the next update.
Before, her prediction stayed off for the rest of the flight. **The protocol
moves to 32 (`20`), so servers and clients are updated together.**

## The cause

400 take-backs across a 500 ms round trip were flown, held 0.2 to 7.1 s and
started 0 to 3 s late, both ends' laws traced at every update. 399 were within
0.092 degree. One was 1.220 degrees off at worst and 0.143 m at the median.

In that one the two ends' laws agreed to the third figure up to step 6696. At
step 6701 the server's wing-borne autopilot had taken up its speed capture
again and the client's had not. Slowing faster than 1 kt/s towards the speed
asked, the autopilot opens its throttle and holds the climb back. The server's
trend read -1.000122 kt/s; the client's came no nearer than -0.997. From there
the server's throttle opened and the client's did not (0.425 against 0.382 at
step 6720), and the throttle integrals stayed about 0.2 apart to the end.

An update put right the motion, the height asked and the pitch integral, and
none of these says which way the capture went.

The flight first seen, 1.954 degrees off in 75, was not traced. It had the same
signs - a throttle and a climb apart from its siblings' to the end - and is
taken to be the same fault; that is inferred, not shown.

## The fix

Every update's own motion now carries, beside the pitch integral, what the
capture holds: whether it holds the speed, whether it took that up early, the
climb it holds back to, and the throttle integral. That is 9 bytes; a full
update is 1,160 bytes sealed, of the 1,232 a datagram holds. The client puts
them on its autopilot before it flies the steps since again. `LAW_STATE` and
`GIVEN_STATE`, which carry the same own motion, are 9 bytes longer too. A
`GIVEN_STATE` is cut into parts by its own count of that motion's bytes, which
first went over a part's 1,024 by 8; it now counts by the motion's own size.

Moving the threshold, or giving it a margin, would only move the hair.

## Verification

`a_speed_capture_one_end_alone_took_up_converting_an_f35b_is_put_right_by_the_servers_words`
builds the parting by telling the client her law with its speed's trend nudged,
0.3 or 0.5 kt/s, so that it happens every time, whichever end alone takes the
capture up. The worst pitch and the median from 5 s after, for 10 s:

| | told | not told |
| --- | --- | --- |
| the server alone took it up | 0.009 degree, 0.4 mm | 0.568 degree, 0.144 m |
| the client alone took it up | 0.008 degree, 0.5 mm | 0.719 degree, 0.224 m |

The test holds both columns, so it fails if the parting is no longer built.
Seen red with the client not putting the speed held on its autopilot: 0.568
degree.

`a_state_packets_stovl_speed_held_rides_with_the_pitch_integral_and_is_read_exactly_or_refused`
walks its flags and refusals: 4 kept, 263 refused.

## What it does not do

The jet-borne and hovering laws' integrals are still not told with each
update. No fault of theirs was seen in these flights. The 400 flights were not
flown again with the fix: at one in 400 they would say little.
