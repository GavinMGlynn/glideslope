# Two server tests skip only for a missing download

**What was wrong.** `server_ai.cmake` and `server_flies.cmake` reported the
test skipped (exit 77) whenever their server exited non-zero, for any reason.
A server that crashed, or refused a good argument, turned them green-ish
("skipped") while they tested nothing.

**What changed.** Both include `skip_or_fail.cmake` and, when the server
stops, call `glideslope_skip_when_not_downloaded` on its exit code and standard
error: skipped for "the weather could not be had", or for "could not download"
unless `GLIDESLOPE_REQUIRE_NETWORK` is set (CI sets it). Any other stop is a
`FATAL_ERROR` carrying the exit code and what the server said. No test-only
switch was added to the scripts.

**Verification.** `the_server_tests_skip_only_for_a_missing_download_and_fail_for_any_other_stop`
(tests/cmake/server_skip_check.cmake) runs each script against stand-in servers
and judges how it ended: a failed download skips (and fails with the network
required); a bad argument (exit 2) fails; a crash by signal fails (stand-ins are batch files on Windows, where the first run showed shell scripts do not run). Eight cases
of eight, asserted. Seen red: with the old scripts restored, the check fails
with "server_ai ... (network '1') skipped, where it should have failed"; the
scripts were then put back.
