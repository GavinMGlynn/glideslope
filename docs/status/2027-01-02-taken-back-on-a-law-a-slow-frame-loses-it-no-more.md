# Taken back on a law, a slow frame loses it no more (2027-01-02)

**What a player saw**: an F-35B taken back from the AI while her STOVL law
was converting her, on a machine whose frame was slow just then, was drawn
kilometres from where she was, and then snapped back.

**Cause.** The server tells her law once. The window client begins her
prediction on it from the next update, at the end of the pass that read it. A
second update in the same pass found the law already used and, taking her for
waiting on one, let that beginning go. Nothing began her again, and the next
update put right a prediction left where she had been handed over, 42 s
before. It has been so since the law was first told (protocol 10,
2026-10-22).

**Found** by main's run 53181987928 (macOS debug, shard 12):
`the_client_with_the_window_taking_back_its_f35b_converting_flies_her_law_on_to_now_and_predicts_her_pitch`
failed once, 774 corrections, the worst 5,215 m, 53 updates held for steps up
to 5,006 ahead. The command-line client begins on the law itself as it is
told, and is not affected.

**Fix.** An update with no new law does not let go of a beginning that has
one.

## Verification

`the_client_with_the_window_taking_back_its_f35b_converting_hears_four_updates_at_once_and_begins_on_her_law`:
the client holds its updates once her law is told and hears four of hers in
one pass (`--test-law-words-together 4`); the test fails if fewer were. Without the fix
it fails as main did: no beginning on the law, 774 corrections, the worst
5,558 m. With it: 39 steps flown on, the clocks 0 steps from the law's, her
pitch within 0.02 of a degree over 590 updates. The five other tests of an
F-35B taken back or taken over by the window client pass.
