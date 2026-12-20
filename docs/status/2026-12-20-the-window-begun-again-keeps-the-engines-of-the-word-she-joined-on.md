### The window, begun again, and the engines of the word she joined on, 2026-12-20

Phase 12a, "The window, begun again on her first word in the loop, keeps
the engines and flight controls of the word she joined on". **Not closed,
and not changed**: a join behaves as it did. What lands is one print, her
first correction after joining, and what was found trying the item.

**What the item is about.** A join given her engines and flight controls
(`GIVEN_STATE`) has them put on at their step at joining (client main,
`Flight::adopt`). The window's frame loop then begins her again on the
first word it hears, a flight's building later (440 to 480 steps on a
Learjet in debug). She is begun on that word's motion with the engines,
actuators and flaps of the step given (`Online::hear`,
`Flight::adopt_to_now`, given none).

**What lands.** The window prints her first correction after joining
("the first correction after joining"), as it does after a take-over.

**What was tried, and taken out** (PR #572, its earlier commits). In
`hear`, she was begun on the given state's own motion and step and flown
on to the word on her held levers. If she ended more than 0.1 m from the
word, she was begun on the word as before.
- A Learjet 35A on final, given about 0.7 s after she appeared, flew on
  440 to 480 steps and ended 0.17 to 0.19 mm from the word in 4 runs. One
  run flew 3,444 steps and ended 2.7 mm off. With her given engines left
  out (a deliberate bug) she ended 7.99 m off.
- Given at 0.1 to 0.18 s after she appeared, flying on did not match. Five
  Mosquito lessons ended 0.6 to 6.6 m off after 2,956 to 6,772 steps, and
  a Windows test 1,624 steps on fell back too. On CI four Mosquito lessons
  then wrecked in their demonstration (run 50542959613). They passed
  locally with the same path, and the cause of the wrecks was not found.
  A fly-on of 1,624 steps also cost a slow Windows debug frame so long
  that 32 words piled up unplaced (run 50564344325,
  `a_client_with_the_window_reading_several_updates_a_frame_compares_every_one_at_its_own_step`).
- **Why flying on diverges is not found.** It is not the wind: both
  sessions were in still air. The guess, untested, is her first steps
  after appearing (trim settling, or something the server holds her on)
  that the client does not copy. A step cap tuned to one scene would be a
  rule that only sometimes holds, so the fly-on was taken out whole.

**Her first correction after joining** (Learjet on final, quiet, Linux
debug): 6.0 and 11.0 m begun on the word as main does, and 4.9 to 8.2 m
flown on. Either way it is metres, where a take-over's is 0.024 mm. Her
first words are placed while her clocks' difference is learnt, and a step
misplaced is a step's flight, 0.6 m on final. This has its own plan item.

**Verification** (Linux debug, under the heavy lock, DISPLAY unset): the
21 lesson shards, the several-updates-a-frame test and the three
compiles-clean-under-clang tests are green with the print alone. The print
was seen in the scene runs above. The selftest hash does not move, because
`selftest` does not connect.
