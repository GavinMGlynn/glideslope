### After a take-over, the window client's stick starts at her levers, 2026-12-02

The Phase 12c item "After a take-over, the window client's stick is not set
from the aircraft's levers", named by the review of #480.

**What was wrong.** Two things, one on each side.

- **The window client** put its stick at her levers only as it joined
  (frontend::keep_held). Taking an aircraft over, it kept the stick of the
  aircraft left - her gear, flaps, throttle, trims - and its first input
  sent them; `--test-pilot`, which flies her gear where the stick has it,
  likewise. And it went on sending that stick from the asking until her
  levers were said.
- **The server** held the aircraft taken on the player's last input - the
  stick of the aircraft left - from the step of the take-over
  (`Fleet::take_over`, `taken->held = player->held`). So the levers a client
  asked for after a take-over were mostly its own again, and an AI
  retracting her gear had it lowered at once.

**What changed.**

- `glideslope_server`: the aircraft taken is held on her own levers, as her
  client is told them (frontend::levers_of, each a 16-bit fraction as an
  input is), until her person's next input; the controls levers do not say -
  brakes, supercharger, throttle offsets, cooling flaps, reverse, STOVL
  selector - are the player's, as before. It says her gear lever and where
  her gear is at a take-over, and at her person's first input since, her
  gear command until it and in it, for a retracting gear.
- The window client (`Online::fly`) sends nothing from asking a take-over
  until the frame loop has taken her up (`Online::taken_over`), her levers
  said; the aircraft left flies on its last input until the server gives it
  to the AI, as through a lost datagram. **The wait is bounded**: a
  take-over unanswered for five seconds, counted in the client's own steps
  (which keep to its wall clock, so a held-up server does not slow them), is
  given up as before, and now says its inputs are sent again - a refusal
  the server could not queue never comes. Five seconds is longer than the 3 s a
  test server once gave a join before dropping it on a loaded runner (the
  join's real wait, cut off there, is not known), and stays
  under the server's 10 s drop of a silent client. Taken up, the stick is put at her
  levers (frontend::keep_held), so the person's input moves on from them and
  `--test-pilot` flies her gear there. It says the stick as it was, her
  levers told, and the first input sent after (frontend::levers_said).
- Test hooks: `glideslope_server --test-ai-gear-cycles` (every AI's
  retracting gear lever down when up, up when down: always moving, her lever
  up saying she retracts it), and `glideslope --take-over-as-her-gear-goes-up`
  (`--take-over-after` waits too for the aircraft ridden in to put her gear
  lever up, having had it down - an event, as her levers are told). Her
  lever down counts only once the take-over may be asked, so the ask follows
  her lever going up and her answer has the retraction's 5 s to arrive in.
  First written, down counted from the start: at 8 s the ask went at once
  if her lever was already up, anywhere in a retraction, and on the train's
  full run (#485) five of these two tests' runs, on macOS release, Windows
  release and Windows clang, landed just after one ended (on macOS, her
  lever down again and her gear at 0.0383), and the check of the situation
  built failed them. Then, the ask held for a fresh retraction after 8 s
  came up to 10 s later, and the test pilot's sine waves had by then flown
  the client's own Learjet into the ground: the server refuses a take-over
  from a wreck, and the test-pilot test failed on every release platform.
  The test now lets the ask go from 1 s; 10 runs of the two tests, all
  passed, linux-release.

Nothing on the wire changes; the protocol number does not move.

**Verification, networked: two tests**, `client_take_over_stick.cmake`,
the window client joined on final in a Learjet 35A (stick gear down, landing
flap) taking over the server's AI Learjet 35A at 3,000 ft as she retracts
her gear, through a relay holding every datagram 100 ms:

- `the_client_with_the_window_taking_over_an_ais_learjet_retracting_her_gear_sends_her_every_lever_first_not_its_own_sticks`:
  the space is the twelve levers keep_held puts - aileron, elevator, rudder,
  pitch, roll and yaw trim, throttle, flaps, mixture, propeller, gear,
  speedbrake - all twelve compared and counted, each sent as told to a
  ten-thousandth. Left out, named: the controls levers do not say.
- `the_client_with_the_window_taking_over_an_ais_learjet_retracting_her_gear_flies_its_test_pilot_on_her_gear_lever_not_its_own`:
  `--test-pilot`, her gear compared; the other eleven are its own sine
  waves (frontend::test_pilot), named left out.

Both assert the situation built: the server says her lever up and her gear
between up and down at the take-over, and the stick's own gear was down.
**And the server's side**: her gear command from the take-over to her
person's first input applied, and in that input, must both be up - the
hold, and nothing sent while the take-over was asked.

**Figures, linux-debug.** The server took her over with her gear lever at
0 and her gear at 0.9267 - retracting. The stick was gear 1, flaps 1,
throttle 0.4991, pitch trim 0.2103 (her on-final start's); her levers told
aileron -0.0015, elevator -0.0508, rudder 0.0002, throttle 0.5369, flaps 0,
gear 0, trims 0, mixture and propeller 1, speedbrake 0. Stick: 12 of 12
levers sent as told, 7 of them differing from the stick's own. Test pilot:
its gear sent 0, as told. On the server, her gear command 0 until her
first input and 0 in it, both runs.

**The hook needed her controller told too.** First written, the cycling
put her gear lever on the model after her controller had flown, as
`--test-ai-flap-lever` does her flaps; her controller's own output still had
it down, and taken over, sim::Controller::to_pilot catches every control up
from that output to the pilot's, so the first word after said her gear at
0.975. The hook now puts the lever on her controller's output too
(`Controller::gear_put`, used by nothing else), and keeps each AI's lever
itself.

**Seen red**, linux-debug, the client's `keep_held` at the take-over taken
out (the server's change and the sending held off left in): both red - the
stick's "the first input after the take-over sent aileron 0/10000, her lever
told -15/10000", and the test pilot's "sent gear 10000/10000, her lever told
0/10000", its own gear down. Green again restored. Then, from the review
of #484, each on the stick's test:

- **The server's hold reverted** (`taken->held = player->held`): red, "the
  server held her gear command at 2667/10000 until her first input and was
  sent 167/10000 in it" - her controller catching up to the player's gear,
  down, and the client seeded from levers told part way there.
- **The client's sending held off reverted** (inputs sent while the
  take-over is asked): red, "her gear command at 0/10000 until her first
  input and was sent 10000/10000 in it" - the aircraft left's stick, gear
  down, the first input she flew.

Green again with both restored.

**Limits, named.** Given up early (an answer later than five seconds), the
old behaviour returns: the client sends the stick it had, the server, already
switched, flies her on it (her gear goes down), and the late answer then puts
the stick at her levers, a jump. This item's test would go red on it.
Her prediction is flown on from the word that gave her
(sim::Prediction::adopt) on the inputs this client last sent - the aircraft
left's - for the steps between that word and now, where the server flew her
levers: a one-way latency's worth of steps, put right by the next
correction. Joining again, the stick is not put at the new aircraft's
levers either (the take-over only, here). Both are 12c tails. And where
her levers are never said at the swap, given up after a minute
(`swap_levers_given_up_after_s`, which says so), the stick is not put at
them: it keeps its own, as before - named in the first tail.

**Brakes and the STOVL selector are the player's** at a take-over, her
levers not saying them: a player in a Learjet taking over a hovering F-35B
gives her a conventional selector. A 12c item of its own; not fixed here.

**Reordering**: the relay holds every datagram the same 100 ms, no jitter,
so an input of the old stick's overtaken by the take-over is not built
here; the server takes only the newest input (`take_newest`), and none is
sent while the take-over is asked.

**The selftest hash**: `src/sim/` gains only `Controller::gear_put`, which nothing the selftest flies calls: `5b8493497b1073e2`, as on main.
