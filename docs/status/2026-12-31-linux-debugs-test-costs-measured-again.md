# Linux debug's test costs measured again; 18 shards (2026-12-31)

This is Phase 14a's "Linux debug shards are cut off at 60 minutes on slow
runners". It stays open: it is ticked once no Linux debug shard has been cut
off at its limit for a week of runs on main and pull requests, from the day
this lands.

## The cause

Twice in two days a Linux debug shard ran its tests at about 1.4 times their
figures in `tests/ci_costs/linux-debug.txt` and was cut off at 60 minutes
near its end:
- #599's run 52733079865, shard 15 of 15, at 1.40;
- #601's run 52896174302, shard 8 of 15, at 1.42: 11,467 s of tests the
  table had at 8,068, cut off after 133 of its 136.

The table had last been measured on 2026-12-06, the longest of four runs. At
15 shards each held about 39.2 minutes of work, inside the 45 (three
quarters of 60) the dealing allows. At 1.42 that is about 56 minutes of
tests, and with the job's setup, past 60.

## What changed

- **The table**, measured with `tools/ci_test_costs.py --finished` from 21
  runs, each test its longest:
  - ten green full pull-request runs from 12-25 to 12-31 (52912356754,
    52876796159, 52750002510, 52733079865, 52159472533, 52116397173,
    51871874956, 51842817768, 51815233711, 51770596430);
  - #601's cut-off draft run, 52896174302, the tests its shards finished;
  - ten scheduled runs, 12-21 to 12-30 (52846551141, 52622792296,
    52416689700, 52165919166, 52000232362, 51847811404, 51666023901,
    51437329909, 51171406570, 50918423515), for the nightly-labelled tests
    and the gust sweep, a seventh of which a debug preset runs each night.
    Between them they hold each of its seven days: 12-21's run
    (50918423515) is there for day 1, whose next run was due after 12-30.
  - Only Linux debug's table is taken; the tool's figures for the other
    presets were put back.
- **Every test Linux debug runs is measured**: 2,546 of the build's 2,552.
  The six not in the table are labelled timing, which no Linux debug run
  runs (the debug presets leave timing out on every event). No name in it is
  no longer a test. Of the earlier figures, 1,369 went up and 413 down;
  20 tests are new to it.
- **Taking each test's longest of 21 runs makes the table a slow runner's.**
  A pull request's 1,948 tests came to 159,861 s against 115,380: 1.39
  times, as the two cut-off shards ran at 1.40 and 1.42.
- **Linux debug from 15 shards to 18** (ci.yml): at 15 each held 53.8
  minutes of work, over 45. At 18, 44.5 on a pull request's way and 44.8 on
  a night's.
- **The nightly's repeat job from 12 shards to 13** (nightly.yml): its five
  repeats of the multi-process tests, at 150 minutes a shard, held 117.5
  each at 12, over 112.5; 108.5 at 13.

## Verification

- `every_linux_debug_ci_test_shard_is_dealt_and_between_them_they_run_every_test_once`
  deals every way Linux debug is dealt - a pull request's, a night's, each
  gust sweep day's, the nightly's repeat job - and fails a shard over three
  quarters of its job's limit. With the new table it failed at 15 shards
  (53.8 of 45, every shard) and then on the nightly's 12 (117.5 of 112.5),
  and passed at 18 and 13.
- `every_preset_ci_deals_has_a_shard_test_of_its_own_and_every_test_job_deals_its_own_row`
  passed: each job's rows are shards 1 to n, each once.
- Owed: a week of runs on main and pull requests with no Linux debug shard
  cut off at its limit.

## Not shown

- **Three more jobs on every run that tests Linux debug, a draft's
  included, and one more a night.** A full run already queues past the
  account's 40 jobs at once, so these wait for a runner. That slows a run
  but does not cut a test off, since a job's limit counts from when it
  starts.
- **The table is pessimistic on a fast runner.** A test's longest of 21 is
  in the middle 1.14 times its figure before, on the pull requests' runs, so
  a typical shard's tests now take about 39 minutes of its 60.
- **The other presets' tables were not measured again here.** Their shards
  were not cut off; each is sized by the same assertion from its own table.
