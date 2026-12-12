# The last two pull-request tests over ten minutes, in thirds

2026-12-12. Part of the open item "Every test a pull request runs takes under
10 minutes on CI's Linux debug" (`docs/COMPLETION_PLAN.md`, Phase 14a), which
stays open: its pieces' figures are still estimates.

## What the first full run measured

#537's full run (48931101961, green) was the first to time its pieces on
CI's Linux debug. Its fifteen shards ran at 0.57 to 1.20 times their measured
cost in the middle (`tools/runner_speed.py`), none slowed. Two tests a pull
request runs were still over 600 s:

- `an_aeroplane_that_goes_around_is_flown_round_and_landed`: 625 s (its
  table figure 554), on a shard at 1.20. The level twin of the rising-ground
  go-around #537 split; it was not split there.
- `every_first_party_source_compiles_clean_under_clang_too`: 607 s (its table
  figure 335), on a shard at 1.07. It compiled 224 sources one after another.

The largest of the rest: 586 s. #537's draft run had the hold-out-of-reach
diversion of the slowest and the fastest at 860 s on a shard at 1.12 that
also held four other tests of 450 to 600 s; on the full run it took 476 s on a
shard at 0.67. That one is watched, not split: one run in two.

## What changed

- **The level go-around is three pieces**, a third of the aeroplanes taught
  the approach each, as its rising-ground twin is - the same family in
  `pr_piece_families` (`tests/unit/test_lesson.cpp`) for both grounds. The
  pieces' coverage test now holds ten tests in 30 pieces, 83 cases, and the
  one flying boat the two wholes each held. Locally 68, 60 and 51 s.
- **The Clang check is three tests**,
  `every_first_party_source_in_the_{first,middle,last}_third_compiles_clean_under_clang_too`:
  `clang_warnings.cmake` takes `-DPART=k -DPARTS=n` and compiles the
  first-party sources at place k modulo n, so each third holds its share of
  the heavy ones. Each part asserts it compiled exactly its share, and the
  whole still at least 80 sources. The three cover every source once because
  each deals by the same place over the same commands, not because any test
  compares them. `ctest -R compiles_clean_under_clang` runs all three. Locally 60,
  55 and 56 s at `-j3` (74 or 75 of 224 sources each).
- **Cost tables**: the two wholes out; the thirds estimated at a third of
  the whole's figure rounded up, on Linux debug a third of the measured 625
  and 607 s. Every table's header says so.

## Verification

- Every new test and the shard-dealing tests of all seven presets pass
  locally (linux-debug).
- **Seen red**: the level go-around's last third left unregistered - the
  coverage test failed "an_aeroplane_that_goes_around_is_flown_round_and_landed:
  5 cases dropped", and passed once restored. The Clang parts dealt modulo 2
  instead of 3 - part 0 "compiled 112 of the 224 first-party sources, not its
  share of 75", part 2 "compiled 0 ... not its share of 74". An unused
  constant at namespace scope added to `src/world/weather.cpp` - its part
  (the first) failed "unused variable", the other two passed; reverted.

## Owed

A green full run's Linux debug figures for every piece, under 600 s, before
the item ticks.
