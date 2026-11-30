### macOS debug's test costs measured again, 2026-12-01

**Not finished.** The table now measures 2,245 of the 2,305 tests of the
build and names the rest; three tests newer than every run the table was
measured from (`an_aircraft_written_with_more_tanks_...`,
`every_refusal_the_document_names_...`,
`every_aircraft_started_again_after_a_flight_...`, #451 and #452) are named
as estimated in `tests/ci_costs/macos-debug.exempt`, to be measured by the
next full run on main. The plan item stays open for them.

**What was wrong.** 110 of macOS debug's tests were in no table and each
counted 60 s.

**Measured.** `tools/ci_test_costs.py --finished` over nine runs, the longest
figure kept: full runs 46356690698 and 46310080671 (every non-sweep test),
and scheduled runs for each sweep day (Mon 43983673373, Tue 45314548432,
Wed 45725279071, Thu 44632773031, Fri 45915804120, Sat 46196280043, Sun
46317841938), since a debug preset runs one seventh of the gust sweep a
night. Only `tests/ci_costs/macos-debug.txt` was kept from the tool's
output; the other presets' tables are untouched. (The Monday and Thursday
runs were red or cut off on other jobs; their macOS debug shards' finished
tests are counted.)

**The check.** `every_test_macos_debug_runs_is_measured_in_its_cost_table_or_named_with_its_reason`
(`tests/cmake/macos_debug_costs.cmake`): every test of the build is in the
table, or `macos-debug.exempt` names it as one macOS debug never runs (Vulkan
tests, Linux-only server tests, the five `timing` tests debug runs leave
out) or as too new, with the reason; a line there that names nothing, or a
test the table now measures, fails. It states the space: 2,305 tests, 2,245
measured, 56 never run, 4 too new.

**Seen red.** With one entry removed from a copy of the table it failed
("1 tests are unmeasured"); with the `estimated` line for one test removed it
failed the same way; with a measured test listed as estimated it failed
("is measured in the table now"). All three reverted.

**Not changed.** No simulation code; the selftest hash is untouched.
