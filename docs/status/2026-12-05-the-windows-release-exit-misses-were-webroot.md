# The Windows release exit misses were Webroot

**What now holds:** on the Windows development machine, the release build's two
end-of-process tests pass 100 of 100 each once their program is allowed in
Webroot SecureAnywhere. The misses were the machine's antivirus, not the
program. CI's Windows runners have no Webroot and never showed them.

## What was seen

Before (2026-11-27, `2026-11-27-the-parent-imagery-tests-exit-crash-was-a-thread-from-outside.md`):
windows-release passed the allocation test 98 of 100 and the locks test 97 of
100. A run either exited 0 without the loader's last call into the program, or
died with 0xc0000409 at exit. A build of main from 2026-11-05, which Webroot
already knew, passed 300 of 300; the same code 41 bytes larger, new to Webroot,
missed 4 of 300. Webroot's `WRusr.dll` is loaded into every process on the
machine and attaches to programs it does not know as they end.

## The change

No code. The owner chose (2026-11-28) to allow the build's programs in Webroot
instead of changing how the program ends. The home edition of Webroot
SecureAnywhere (26.4, engine 9.0.46) has no folder exclusion: only *PC Security
→ Block/Allow Files*, which recognises a file by its contents. So an allowed
program stops being allowed when it is rebuilt. If misses come back after a
rebuild, re-allowing the rebuilt programs comes first.

Allowed on 2026-12-05:
`C:\Development\glideslope\build\windows-release\tests\glideslope_tests.exe`,
the program both tests run.

## Verification

The same `glideslope_tests.exe` (built 2026-12-05 09:39), no rebuild between
the allow and the runs. Each run was started directly, 100 times per test, and
passed only on exit code 0 with the test's own line from the loader's last call
on its output, which is what the ctest checks:

| test | passed |
|---|---|
| `a_program_that_has_ended_can_still_allocate_until_its_last_thread_is_gone` | 100 of 100 |
| `a_program_that_has_ended_can_still_take_the_standard_librarys_locks_until_its_last_thread_is_gone` | 100 of 100 |

A three-run trial before the 100 also passed. This build was not run 100
times before the allow: the rate it is set against is the 2026-11-27
figures (98 and 97 of 100 on main and #422's branch, 4 of 300 on a binary
new to Webroot), so "none missed once allowed" rests on those, not on a
before-and-after of the one file. The state hash is not moved: no
code changed.
