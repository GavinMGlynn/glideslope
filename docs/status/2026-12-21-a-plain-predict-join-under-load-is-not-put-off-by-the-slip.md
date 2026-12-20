### A plain `--predict` join under load is not put off by the steps let slip, 2026-12-21

Phase 12a: "A command-line client that never asks for her levers". **Still
open; nothing in the code changes.** The 2026-12-20 note's likely cause - the
server letting steps slip after her word, told to a plain client by nothing -
was measured, now that protocol 41 tells every own motion the steps let slip,
and it is not the cause.

**Measured** (linux-debug, x86-64-v3, the S.23 plain joins of
`client_joins_s23_flaps_out.cmake` beside 40 busy loops, three runs each, with
diagnostic lines in `glideslope_cli` since taken out):
- Placed, giving not held: -280, -306 and -153 steps from the word she began
  on (300, 312 and 214 steps caught up).
- Placed, giving held 600 steps: +182, +49 and -277.
- Two of the held-giving runs had nothing slip after the server's start, and
  were still +182 and +49 off.
- Where steps slipped (385 to 392), they slipped before the word she began
  on, not after it; input 0's field said so. Taking them off the count would
  leave her about +86 to +238 off.

**What the traces show instead.** She begins 1.7 to 2.5 s after the first
word with her, because her model is not yet built (45 to 74 starts refused).
By then the server is behind or catching up: with the giving held its clock
runs 437 to 487 steps ahead of hers. A plain client is told nothing of what
the server owes at that word, and that backlog is the likely missing term.
Not yet shown: the backlog at her word set against each run's placing.

**Next.** Say the server's backlog at the word (a new field, a protocol
change), or begin her count from a word sent after her model is built. To be
measured, red as now, before either is chosen. No web searches were made for
this note.
