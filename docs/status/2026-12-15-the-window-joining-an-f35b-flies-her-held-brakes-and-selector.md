### The window joining an F-35B on her key flies her held brakes and selector, 2026-12-15

Phase 12a, "The windowed client joining an F-35B on her key flies the brakes
and selector it is told". Closed.

**What is still not true first.**
- **Without a law the brakes and selector told are not flown** by either
  client, as before: a join on her key with no law flies her model's levers
  until the first input, and only a transient follows.
- **The new scenes were run idle, not under load.** The lost scene is the
  one measured beside busy loops (2026-12-14).

**What was wrong.** Since #547 the window flew the steps owed on
`GIVEN_STATE`'s levers, brakes and selector (`frontend::held_on_law`), but
the controls its first input was built from kept the window's own brakes
(off, airborne) and a selector worked out from `LAW_STATE`
(`frontend::selector_told`). Until the server applied that input, her
prediction flew those; the server flew her held ones.

**The change.**
- Joined under her law with `GIVEN_STATE` said, the window's controls take
  her brakes and selector from `held_on_law`, as the steps owed do
  (src/frontend/client/main.cpp). The brakes' hold key leaves them there
  until the person's own brakes move, as a start on the ground leaves its
  brakes on. Without `GIVEN_STATE`, the selector is worked out from
  `LAW_STATE` as before.
- The window says its first input after joining with her brakes and
  selector after the levers, as the server says what it holds her on
  (src/frontend/client/online.cpp).
- client_stovl_join.cmake holds that whole line to the server's in every
  scene with a first input checked, and gains two scenes, built as
  server_stovl_join.cmake's of the same names:
  - `braked`: A puts her selector off and her brakes on (0.8, 0.6) while
    her law flies her jet-borne, and leaves once the server has it. Test:
    `the_client_with_the_window_joining_an_f35b_on_her_key_braked_with_her_selector_off_flies_the_brakes_and_selector_the_server_holds`
    (port 25068).
  - `heavy`: at her model's own loading, too heavy to hover, her law holds
    her wing-borne with her selector held on; A brakes and leaves. Test:
    `the_client_with_the_window_joining_an_f35b_on_her_key_too_heavy_to_hover_flies_the_selector_the_server_holds_not_her_laws`
    (port 25087).
  - Both also require A to have left as the scene needs, the server to say
    it holds her on those brakes and that selector, the stage (not
    wing-borne; wing-borne), steps owed flown on the whole held line, and
    her pitch within half a degree over at least 600 updates.

**Seen red.** main.cpp's change was reverted, the print and the test
kept:
- braked: red, "B's first input after joining, which it flew her on until
  the server applied it, was ... left_brake 0.0000 right_brake 0.0000
  selector 0.0000" where the server held her on `left_brake 0.8000
  right_brake 0.6000 selector 0.0000`.
- heavy: red, the same first input, where the server held her on
  `left_brake 0.8000 right_brake 0.6000 selector 1.0000`: the selector
  worked out from `LAW_STATE` is off, as well as the brakes.
The revert was then undone.

**Green** (Linux debug, no display, under the heavy lock):
- braked: first input and 306 steps owed on `left_brake 0.8000
  right_brake 0.6000 selector 0.0000`, the server's; pitch within 0.045
  degrees over 716 updates, median 2 mm, worst 5 mm; 191 s.
- heavy: first input and 301 steps owed on `left_brake 0.8000 right_brake
  0.6000 selector 1.0000`, the server's; pitch within 0.003 degrees over
  715 updates, median 0 mm, worst 3 mm; 70 s.

**Verification** (Linux debug, no display, under the heavy lock): 34
neighbouring tests, all green with the change restored - both new scenes
(117 s and 66 s), the command-line join, lost, braked and heavy scenes, the
window's join and lost scenes, every windowed take-over test (the C172P
flaps one among them), the three compiles-clean-under-clang tests, the
shard and nightly checks, and the test-ports check.

**Cost.** Not yet measured on CI. Here, idle on Linux debug, the braked
scene took 117 and 191 s, the heavy one 66 and 70 s. Every table but
macos-debug takes the heavy scene at the command-line scene's figure and a
fifth more (146 s on Linux debug), and the braked scene at the 191 s it took
here, the other presets in proportion (224 s on Windows debug).
