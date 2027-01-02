# Ready for a stranger to fly, run a server and send a change (2027-01-02)

**What is not done**: nobody has opened a browser-downloaded copy on macOS or
Windows, and the downloads are unsigned. What a server leaves undefended is
listed in `docs/THREATS.md`.

The player's guide said there was nothing to fly. Writing it against the
programs, and re-reading `docs/THREATS.md` against the code, found four things
wrong with the programs themselves. Each is fixed here.

- **No key moved the landing gear.** A flight begins in the air with the
  wheels up, so a player in any of the eleven aircraft whose gear retracts
  could not put it down; only the AI could. **G** does, and brings it up.
  While the AI flies her the player's lever follows hers, so a gear the AI had
  down stays down as she is taken back, alone or on a server; the other
  levers go to the player's, as before.
- **A flight begun alone was not trimmed.** A server trims a player's aircraft
  and keeps the trim; the client flying alone did not, and a Cessna left alone
  pitched up 26 degrees in five seconds. It now starts her as a server does,
  unless `--attitude` or `--on-ground` says how she starts.
- **A server's words could carry an escape to the player's terminal.** A
  session's name, a METAR, a forecast's time, an aircraft's ids and a
  dataset's name were read as any bytes. Every message's reader now refuses
  text outside printable ASCII, and every writer sends `?` for it. No layout
  changed, so the protocol version stays `2A`.
- **Asking for lessons could pile up threads on a server.** Each ask started a
  thread to find where the lesson is taught, and a dropped one ran on. At most
  two are now found at once for one aircraft; another ask is refused, and the
  lesson already asked for stands.

New documents: `docs/GUIDE.md` rewritten, `CONTRIBUTING.md`, `SECURITY.md`,
and the forms for issues and pull requests. `docs/THREATS.md` was rewritten
against the code, and `PROJECT_STATUS.md` begins with today.

## Verification

Linux release, each test seen to fail on a deliberate bug:

- `the_keyboard_puts_every_retractable_gear_down_and_up_again_with_g`: lever
  and wheels, eleven aircraft, five with fixed gear. On a server a 737's HUD
  read `GEAR DOWN` after G, her prediction's median error 0.000 m.
- `an_aircraft_taken_back_from_the_ai_in_the_window_keeps_her_gear_where_it_has_it_until_g_is_pressed`:
  a 737-300, alone and on a server, each half seen to fail by itself.
- `every_aircraft_flown_alone_in_the_window_and_left_untouched_stays_level_where_she_began`:
  sixteen, each within 1 ft after ten seconds. Untrimmed, the 737-300 went
  214 ft.
- `no_message_with_a_byte_outside_printable_ascii_in_any_of_its_words_is_read`.
- `a_client_asking_for_eight_lessons_at_once_has_two_looked_for_and_the_rest_refused`,
  on a server that finds nowhere until it ends; unbounded, eight were looked
  for.
