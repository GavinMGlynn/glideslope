# The systemd test reads its held seconds as numbers, 2026-12-20

Phase 12a tail. `a_server_started_by_systemd_accepts_a_client`
(`tests/cmake/deploy_systemd.cmake`) checks that the client heard her
aircraft for half a second, from its "my aircraft heard from F s to T s"
line. It turned those seconds into milliseconds by dropping the point and
then the leading zeros with `string(REGEX REPLACE "^0+([0-9])" ...)`.
CMake's REGEX REPLACE matches `^` again after each replacement, so
"0708" became "78". On CI (run 50542959613, Ubuntu linux-debug) a client
heard from 0.175 s to 0.708 s, 533 ms, failed as "heard only -97 ms".

Now each value must match `^([0-9]+)\.([0-9]{3})$` (or the test fails
saying so), and is read as whole seconds times 1000 plus "1ddd" less 1000.

**Verification.** The old and new readings side by side, through
`cmake -P`:

| printed | old | new    |
|---------|-----|--------|
| 0.708   | 78  | 708    |
| 0.175   | 175 | 175    |
| 12.034  | 12034 | 12034 |
| 0.000   | 0   | 0      |
| 280.500 | 280500 | 280500 |

The test passes on a local Linux debug run (2.05 s). That run's figures
did not hit the old fault, so the CI run is the red.

Nothing else changed; the selftest hash does not move.
