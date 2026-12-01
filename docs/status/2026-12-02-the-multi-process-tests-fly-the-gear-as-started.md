# The multi-process tests fly the gear as the aircraft starts

The item's second half, and the whole of it now: "Many airborne tests fly
with the gear down without meaning to". The unit tests' half is
2026-12-02-airborne-tests-fly-with-the-gear-the-aircraft-starts-with.md.

**What was wrong.** Both clients' own pilots made their controls from
nothing, so `sim::Controls::gear`'s default, down, went to the server with
every input: `frontend::test_pilot()` (the window client's `--test-pilot`,
and glideslope_cli's `--predict`), and glideslope_cli's `--fly` stick. Every
multi-process test lowered the gear of an aircraft whose gear retracts from
her first input, though a player joins airborne with it up.

**What changed.**

- `frontend::test_pilot(sequence, gear)`: the gear is its caller's to say.
- The window client's `--test-pilot` flies her gear where the stick has it -
  kept from the levers the server held her on as she joined
  (frontend::keep_held), her start's - or where `--test-pilot-gear up|down`
  says.
- glideslope_cli's `connect` takes `--gear up|down`, held by `--fly`'s stick
  and `--predict`'s test pilot, and **refuses either without it** (exit 2,
  said): it cannot know her start before her first input, since it asks for
  her levers only with `--from-held`. `--from-held` flies the gear the
  server held her on, and `--stovl-land` lands her vertically, its gear now
  stated down in its code; `--gear` beside either is refused. The
  `connect --server` and `connect --online` forms take it too, for `--fly`.
  `connect`'s argument limit went from 37 to 39 for the two words.
- Every client a multi-process test flies states it: 51 `--gear up`, none
  down - every one is an airborne start, or an AI's airborne aircraft taken
  over, and none means it down.
- `tests/tools/clients_gear_stated.py`, run by
  `every_client_a_multi_process_test_flies_states_her_gear_or_flies_the_one_she_started_with`:
  the audit. Its space is every statement or `COMMAND` in tests/cmake/*.cmake
  and tests/CMakeLists.txt holding `--fly`, `--predict` or `--test-pilot`
  outside comments - 77 today: 51 up, 0 down, 8 flying the server's levers
  (`--from-held`), 7 landing her (`--stovl-land`), 1 the window client's
  test pilot as her levers put it, and left out, named: 8 the server's own
  `--fly ID@LAT,LON`, and 2 that start no client (the server's flags listed
  for its help; glideslope_cli refusing a bare `--fly`). Down is allowed only
  in a file its `MEANT_DOWN` names, with why (none today).

**Seen red**, each on a copy of tests/: `--gear up` taken off one of
server_slots.cmake's four clients failed as "flies her with her gear
unstated" (1 failing of 77); `--gear up` added beside server_stations.cmake's
`--from-held` failed as "--gear beside --from-held or --stovl-land";
`--gear down` in server_slots.cmake failed as "gear down, its file not in
MEANT_DOWN"; `--test-pilot-gear sideways` in client_on_server.cmake failed as
unstated.

**Figures that moved.** None: every test whose script changed, the window
client's `--test-pilot` tests and both audits - 74 tests, run in two
batches in linux-debug - passed with their bounds as they were. The
aircraft these clients fly are a C172P or a PA-28, whose gear is fixed, or
an F-35B on `--stovl-land` or `--from-held`, whose gear was already the
server's, so the wrong gear lever moved no figure; it would have the first
time a test flew a retracting-gear aircraft on its own pilot. Skipped: the
live language-model tests (no key in the run), and the server's window test
(no display, as asked).

**Both clients build on Windows** (tools/windows_build.sh, windows-debug,
`glideslope` and `glideslope_cli`).

**Selftest hash.** Not moved: `5b8493497b1073e2` in this branch's
linux-debug build and in main's, alike - nothing under `src/sim/` changed.
