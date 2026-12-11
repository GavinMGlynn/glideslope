# A slowed CI runner is told from a test that hangs (2026-12-12)

**What failed.** #525's full run 48106004984, linux-debug 3/15: one Ubuntu
runner ran at about a third of its usual speed. Six tests ran out their
ctest limits (an A380 orbit test at 900 s, its measured cost 281), and the
job was cut off at its hour. Nothing in the log said the runner was slow, so
it read like six hangs.

**What changed.** `tools/runner_speed.py`, run by each Linux test job:
Ubuntu linux-debug, Ubuntu linux-release and Rocky 9 linux-release, 26
shards on a full run.

- **Before the tests** it names the processor and how many there are, and
  keeps `/proc/stat`'s count of processor time.
- **While they run** the step's output is `tee`'d to `ctest.log`, and every
  five minutes a line says how fast the tests done so far ran against their
  measured cost in `tests/ci_costs`. These lines are what a job cut off at
  its limit leaves; #525's was cut off, not failed. Whether GitHub runs an
  `always()` step after a job's own time limit is not documented.
- **After them**, in "The runner's speed" (`always()`), it gives:
  - the time stolen from the processor;
  - the middle ratio of each test's time to its measured cost, with the
    middle half;
  - each failed test, as one on a runner at its usual speed ("the test's
    own - a hang, if it timed out") or on a slowed one.

  A middle at or over 1.6 puts a "A slowed runner" warning on the run's
  page. The ctest line itself is unchanged, as `tests/cmake/ci_shards.cmake`
  requires.

**The figures behind 1.6.**

| Runs | Middle ratio |
|---|---|
| #533's green full run 48773393466, 26 Linux shards | 0.63 to 1.14 |
| This item's draft run 48789029744, 15 linux-debug shards | 0.56 to 1.25 |
| #525's slowed shard, its real log run through the script | 3.06; the warning given, each of its six timeouts told as the slowed runner's |

The draft run's 15 shards ran on five processors, with the speed tracking
the model: AMD EPYC 9V45 at 0.56 to 0.62 (five shards), EPYC 7763 1.00 to 1.13
(four), EPYC 9V74 0.79 and 1.04, Xeon Platinum 8370C 1.16 and 1.25, Xeon
Platinum 8573C 0.99 twice. Every one said 0.0% stolen. The slowest usual
runner, at 1.25, is 0.35 under the threshold; #525's slowed one is 1.46
over it.

**Verification.** `a_slowed_ci_runner_is_told_from_a_test_that_hangs` runs
the script over six made-up runs, each asserted, with the count of cases
asserted:

1. at its usual speed with a hung test, said to be the test's;
2. at a third of its speed, with the warning and each timeout said to be the
   runner's;
3. 25% stolen;
4. ctest's lines in every form a shard's log has: a repeat's interim line, a
   crash, a skip, a test not in the table, one too short to count, with time
   stamps;
5. a job whose tests never began;
6. the watch's lines.

**Seen red** with the threshold set to 100 (case 2 failed), with steal
read from the wrong field of `/proc/stat` (case 3 failed), and with the line
pattern as first written (case 4 failed). That pattern read a "Not Run" test
as a failure, and took a failed regular expression's time from the
expression it quotes. Both were found in review. The watch's case waits for
its two lines, not for a second of the clock. The step's shell
was run locally with a stand-in ctest that exits 8: the step exited 8, the
watch wrote its lines, and the report read the `tee`'d log.

**Not claimed.**
- **Steal does not tell.** GitHub's Azure runners report no steal, 0.0% on
  all 15 shards; the speed ratio is what tells a slowed runner.
- **Windows and macOS jobs say nothing yet.** Nor do the nightly's or the
  gust sweep's Linux jobs.
- **A runner slowed only part way through** shows in the watch's lines, not
  in the middle ratio over the whole shard.
- **Nothing is re-run on its own.** A slowed shard is named, not retried.
