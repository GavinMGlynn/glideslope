# A plain `--predict` join under load: the cause found, not fixed

**Not done.** Phase 12a, "A command-line client that never asks for her
levers". The item stays open: beside 40 busy loops she is still placed
hundreds of steps off. This file records why, and what was tried.

## Red as now

The S.23 plain join scene (`client_joins_s23_flaps_out.cmake`'s PLAIN
form), Linux debug, beside 40 busy loops, a ±6 step assertion added:

- giving held 600 steps: 52, -349 and -366 steps off;
- no giving: 0, -1 and -2.

Three runs each: a thin sample.

## Cause, from one run's trace

Likely not in glideslope_cli's join. In one held-600 loaded run the server began
her join 416 steps behind, caught up at about 20 steps a second, then let
200 steps slip at 8.9 s and 9 more after. Her first clocks' difference
was known only at 10.5 s, some 7 s after she began, so about 209 steps of
the server's later slips fall inside her placement. No count made at the
join can foresee them. A client that asks for her levers learns what was
let slip (protocol 40's `asked_due_on`); a plain client is told nothing.
A fix appears to need the server to tell plain clients what it let slip:
inferred from that trace and the two client-side tries below, not shown.

## Tried, not landed

1. Beginning on the first word that says one of her inputs was applied:
   quiet 0 and -1; loaded -218, -299, -15 and -458. Worse.
2. That, with her catch-up counted on the machine's clock, not the paced
   one: quiet -1 and 0; loaded -8 and -155. Still red.

Both were reverted; no code changes land with this file.
