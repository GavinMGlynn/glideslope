# The pre-push hook tests a fresh working copy (2026-12-01)

The pre-push hook exited at once when the working copy had no
`build/linux-debug`, and chose its quick tests from that build's own ctest
cost data, which a build that has run no tests lacks. Either way a fresh
working copy - every agent's new worktree, every train's - pushed untested
without a word: two pushes of #463 went that way, reported as passed.

Now a working copy without the build is refused, saying why and that
`GLIDESLOPE_PUSH_QUICK=0` pushes untested knowingly (it cannot configure one
itself: a fresh worktree has no submodules); and without local cost data, the hook takes the quick tests (under 5 s) from
CI's committed `tests/ci_costs/linux-debug.txt`, says so, and fails if it finds
none to run.

**Verification:** run by hand from train #465's fresh worktree, with no
`build/linux-debug`, the hook refused the push with that message (exit 1).
Run from the main working copy with its cost data path pointed at a file that
is not there, it said it took the quick tests from the committed figures and
ran them: 738 of 738 passed. Note `core.hooksPath` is the main working copy's `.githooks`, so
every worktree runs main's hook: this takes effect once it is on main.

**Its test:** `the_pre_push_hook_runs_thousands_of_quick_tests_and_not_the_live_one`
(tests/cmake/githooks_pre_push_quick.cmake) now also runs the hook in its
scratch repository with the build's cost data removed - it must say it took
the quick tests from the committed figures and pass all 3000 - and with no
build at all - it must refuse, naming `GLIDESLOPE_PUSH_QUICK=0`. Seen red:
main's hook fails the first ("did not pass 3000 quick tests"), and this hook
with its refusal put back to `exit 0` fails the second ("did not refuse").
