### Phase 12a's join-placement items close on their figures, 2026-12-21

Phase 12a: seven items on where a joining client places her first steps.
**Closed by the owner's decision (2026-12-21) on today's measured figures.**
Nothing in the code changes, and none of the seven is fixed beyond what is
said below.

**Why.** On 2026-12-14 Phase 12a had three open items, all waiting on their
clocks. From then to today the join-placement work closed 27 items and opened
27 tails, mostly about joins beside 40 busy loops or with givings held 5 to
10 s on purpose. CLAUDE.md's own rule is that drift is measured and bounded,
not treated as a bug, and this is not a competitive game: a join placed some
steps off is put right by her next correction. From here a join-placement
figure is written in its status file, not opened as a plan item, unless a real
CI or nightly run fails on it.

**The figures each item closes on** (all measured; sources in the status files
named):
- **A join's giving counted before her client's clock begins.** Both clients
  count her levers' round trip from the word she begins on: glideslope_cli -4
  to 0 steps (#557), the window -2 to 3 quiet. #576 counts the window from
  that word's own asking: 0 to 1 step off held 6 s before joining (1, 0, 0 on
  its final code; -1 on its first push).
- **Beside a loaded machine.** Beside 40 busy loops, 0 to 25 steps off with
  nothing slipped after her word, to -274 with 93 to 388 slipped (protocol 40
  notes). The window reads a server behind but not slipping during her
  building as slow, by up to 30 steps, about 41 m at 165 m/s (#576's note).
  Not held to the item's -12 to +7.
- **The window's pace over the words read.** #580's first try measured
  glideslope_cli's pace this way: -394 on a 0.6 server with the pace ignored,
  -39 to -18 beside 8 busy loops with it, and -168 on CI's Ubuntu debug. Over
  the asking's span, as #580 landed, -5 to 0. The window still measures over the words read. It is not measured
  on a slowed server, and real servers run at full pace.
- **The window's 449 steps with the giving held 600.** Fixed in its own
  change: the round trip is flown from the word that began her again, -2 to 3
  quiet. Beside 40 busy loops with the giving held, -25 to 21.
- **The window keeping the joined word's engines.** Not done: tried and taken
  out (2026-12-20). Flown on from her given state she matched to 0.19 mm given
  0.7 s after she appeared, but was 0.6 to 6.6 m off given within 0.1 to 0.18 s
  of it; cause not found.
- **The window's first correction while her clocks' difference is learnt.**
  5 to 11 m, once after joining, where a take-over's is 0.024 mm; within the
  20 m the window may hide.
- **A take-back on her law flying the steps let slip after its input.**
  Neither client takes those steps off a take-back's count. Protocol 41 says
  them, and her next correction puts her right. Not measured.

**Left in Phase 12a.** The plain `--predict` join under load (PR #579, being
fixed), and the three clock-gated items: the held-up-unevenly test, the F-35B
nightly tests and the engine-stop test.

**Verification.** Docs only: the figures are the measured ones in the status
files of #557, #574, #576, #578, #579 and #580 and the protocol-40 notes, as
quoted; the -168 and -39 to -18 are from #580's earlier commits (c73238b5,
84203666), before its pace moved to the asking's span.
