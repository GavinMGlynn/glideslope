# Project status

**What this file is.** The single source of truth for what actually works, and
the place detail belongs. `FEATURES.md` says what the simulator should be;
`COMPLETION_PLAN.md` says what order it gets built in and how each item is
verified; this file says what is true *today*, with the gaps named first.

**Never describe a partial module as working.** "Working" means 100% of what it
claims. Anything less is reported with the missing part named *first* — "terrain
streams and draws; nothing collides with it yet", never "terrain works".

**Words used here.** *Gearstick* is the author's earlier project, a racing game,
whose build, documents and discipline this one follows. *The brief* is the
design brief that became `REQUIREMENTS.md`. *Presentation* means anything that
draws, opens a window, reads an input device or plays sound. A *tail* is work
found along the way and added to the bottom of `COMPLETION_PLAN.md`. *Locally*
means the development machine: Rocky Linux 10 under WSL, with GCC 14.3.1;
anything proved elsewhere names the CI run.

---

## Today, 2027-01-02

**1.0.0 is the first release.** What does not work, first:

- **Flying.** The F-35B flies the F-35A's published approach, her lift fitted
  to an accident report's figure. The Cessna 172, the Cessna 182 and the Cub
  fall short of their handbooks' ceilings. The F-15C stalls at 110 knots
  against her manual's 100.
- **The world.** At speed the ground can arrive late ahead of an aircraft.
  Buildings are seen and never collided with, and nothing stops a player
  flying into an AI aircraft. Where two runways cross at different slopes the
  surface is up to two-thirds of a metre off one's line.
- **Online.** The window does not smooth the server's corrections, which can
  be metres after a long frame or behind a slow server. Once, a take-over of
  another player's aircraft was not refused, and why is not known. There is no
  public server.
- **Lessons.** The Learjet's take-off lesson cannot catch an early rotation,
  some stall demonstrations lose more height than the lesson allows, and a
  turns lesson flown well is now and then debriefed to hold the bank steadier.
- **The programs.** On Windows the client can crash as it closes. Two clients
  starting on one empty Cesium cache can stall each other for over fifteen
  minutes. In one test of the windowed client the copilot has not been seen to
  answer. The downloads are unsigned, and nobody has opened a copy downloaded
  through a browser on macOS or Windows.

What works: sixteen aircraft, all drawn and heard, flown by a person or the
AI over the whole Earth's terrain, imagery and buildings in live weather;
routes, circuits and landings by the AI, and by a copilot's plan; checklists
for every aircraft and 42 lessons for seven classes; up to four players on a
server anyone can run; and a package for Linux, Windows and macOS that CI
builds and runs. 508 of the plan's 523 items are ticked. Of the 15 left, two
are postponed (a signed Mac download, a public server) and the rest wait on
clean nightly or CI runs.

Each of these has its entry in "Gaps" below, in `COMPLETION_PLAN.md` or in
`docs/status/`, with its figures.

## The phases up to 2026-10-02

**A record, not the present.** It was this file's summary at the end of Phase
8, added to since where a part of it changed; where it and "Today" differ,
"Today" is right.

**Every numbered phase is ticked, 0 to 8; what is left is the tails** at the
bottom of `COMPLETION_PLAN.md` - flight-model shortfalls, flakes and CI
costs, and features named but not built (Phases 7 and 8, at the end of this
summary, and the gaps below say which).

**A Cessna 172P flies to its handbook over the real ground, in the real weather,
with a HUD and flight controllers, and the ground is drawn - satellite imagery
on the DEM, lit by its slope, over the whole Earth; the terrain is streamed
ahead of an aircraft and let go behind it, shown with the imagery off.** JSBSim is
built and linked and steps at a fixed 120 Hz, and glideslope's Cessna 172P lands
inside its tolerance on all nine published-figure checks; its state can be
captured and restored; `glideslope_cli selftest` flies a fixed five-minute log
and every package flies it - on Linux the tarball and, since 2027-01-01, the
same folder as one AppImage, each run on stock Rocky 9 and Ubuntu 24.04; the
five release builds fly every check to the same
numbers. `glideslope_cli height LAT LON` gives the Copernicus DEM's height
anywhere, fetching the tiles and geoid it needs, and the client's flight stands
the Cessna on that ground. The client flies it from the keyboard, joysticks,
HOTAS and yokes, with a HUD that tests read back out of the frame, and every
platform's package draws a frame of it on Vulkan, Direct3D 12 or Metal: sky,
HUD and the terrain, drawn by Cesium Native from the DEM over the whole Earth
since 2026-12-24, a whole-degree cell the coarsest tile and nothing below the
horizon asked for - its far tiles from the DEM's overviews, and only
the byte ranges it reads fetched (2026-12-05), over connections kept for the next (2027-01-01) - with EOX's Sentinel-2
cloudless imagery on it - and where that imagery cannot be fetched, on the
DEM's own colours, the client
saying so (2026-10-28) - cached imagery gone stale and refused included,
which crashed it as it closed until 2026-10-30 - and since 2027-01-01 the
world's buildings standing on it, Overture's from OpenStreetMap and the
satellite surveys, within 4 km of the eye, seen and never collided with, and let
go behind it, the client's memory level over 56 km of Sydney. There
are sixteen aircraft, fifteen of them drawn from FlightGear models, and a
server that flies them for up to four clients, each predicting its own and
drawing the rest (Phase 6, below). The weather is real: METARs and winds aloft, fetched live,
set JSBSim's wind, temperature and pressure, and the air moves as a pattern of
its own - gusts, turbulence, a boundary layer, reported shear, microbursts,
thermals and the terrain's lift - the same on every machine - and the weather
is seen: cloud decks where the METAR puts them, haze from its visibility, and
rain or snow.

**Phase 0 is complete — 7 of 7 items.** What exists is the ground everything
else is built on, one line per item, each verified:

1. a C++20 build with presets for Linux, macOS and Windows (MSVC and clang-cl);
2. a configure that refuses 32-bit toolchains and compilers below their floors;
3. warnings that are errors in every build type, on every compiler;
4. configure-time checks that the simulation includes and links no
   presentation, and a test that reads the CLI binary's real dependencies;
5. CI in which every preset configures, builds and passes its tests on its own
   platform;
6. a package per platform that runs from wherever it is unpacked;
7. these documents.

Every check above was also made to fail on purpose, and was seen to.

**Phase 1, the feel, is complete — 7 of 7 items.** JSBSim pinned and built; a
fixed 120 Hz step; the Cessna 172P flying to its handbook; state capture and
set/resume; the selftest's replay hash; the same flights on every platform; and
a packaged CLI that flies — each proved on every platform.

**Phase 2, the world, is complete — 12 of 12 items**, each proved in CI on
every platform: Earth-centred, Earth-fixed positions; a camera-relative
floating origin; reversed depth; a window and a GPU device on Vulkan (Linux,
and Windows through lavapipe), Direct3D 12 and Metal; the Copernicus DEM, read
directly, with a height query anywhere held to surveyed runway ends and
coastlines; and collision terrain the Cessna rests on (run 35241851702);
flight controllers; the HUD; the client's test flags; frames from CI and every
package (CI run 35244380011, package run 35244379942); and Cesium Native
drawing the open-data terrain, with open imagery on it (CI run 35331164089,
package run 35328306817). Windows took three tries: MSVC's limit on a path's
length, then a test tool's `sscanf`. What remains of the world is in tails:
buildings (terrain covers the whole Earth since 2026-12-24). Runways are flat
in the collision ground since 2026-10-01.

**Phase 3, weather, is complete — 4 of 4 items**, proved in CI on every
platform (run 35250647710) and fetched by every package (run 35248205205):
METARs from aviationweather.gov; winds aloft from Open-Meteo; both in JSBSim's
atmosphere, with MIL-F-8785C turbulence; and new reports blended in during a
flight. Since 2026-11-12 every aircraft is trimmed in the
session's temperature and pressure and started moving with its wind, not
handed them on her first step.

**Phase 3b, wind that shears and gusts and hazardous air, is complete — 7
of 7 items**, proved in CI on every platform (runs 35331164089, 35336574855
and 35363959900): the same air on every machine, a METAR's gusts flown, the
wind near the ground as a boundary layer, reported wind shear, microbursts,
thermals and mountain waves, and weather you can see. **Phase 5, aircraft
choice, is complete - 15 of 15 items** - aircraft as data; the
Mosquito FB Mk VI, written here from its trials and Pilot's Notes and held to
fourteen of their figures, proved in CI on every platform (runs 35387301607
and 35409102752); the light aircraft from JSBSim's models - the Cessna 182S,
the Piper PA-28-180 and the Piper J-3 Cub, each made to fly to its handbook's
figures (CI run 35417893114); and the airliners - the Airbus A320 and the
Boeing 737-300, 747-400 and 787-8, held to their airport-planning documents
and type certificates (CI run 35423458464); and the fighters - the F-15C and
F-22A, held to the Air Force's and the Department of Defense's figures (CI
run 35430601204); an Airbus A380-841, written here from Airbus's and the
certifying authorities' documents (CI run 35435906751); a Gates Learjet 35A,
written here from its flight manual and NASA's measurements of the Learjet 23;
and the F-35B and B-2A, written here from what little is published of them
(CI run 35442214130); and any of them chosen at start, `--aircraft`, in the air or
on the ground (CI run 35442214130); the HUD's Mach number and flight level
for a fast aircraft; and water where the DEM's water body mask says it is,
on which a landplane ditches (CI run 35449051367); and the Short S.23
Empire flying boat, which takes off from the sea and from a lake, alights on
water and comes to rest afloat (CI run 35472220036). Fourteen of the sixteen ship a
visual model from FlightGear's aircraft, licensed, placed on the aeroplane
they draw and **drawn**: `--view` shows the aeroplane from the cockpit, from
ahead, behind, either side or above, or in an orbit around it, and V steps
round them. With that, Phase 5 is complete - 15 of 15.

**Phase 4, autopilot and navigation, is complete — 4 of 4 items**, proved in
CI on every platform (runs 35363959900, 35372183417 and 35378850716): the
holds for heading, altitude, airspeed and vertical speed; flight plans flown
past their waypoints; the user/AI controller swap; and `--autopilot`, with
which the client's AI flies a plan. It was begun before Phase 3b was
finished, which it should not have been; its work stopped until 3b was
proved. **Phase 5b, terrain providers, is complete — 5 of 5 items**: Cesium ion
and Google Photorealistic 3D Tiles with the user's own token or key, each
with its attribution on screen, and the gap between visual and collision
terrain measured at reference airfields. A tileset its provider refuses -
Google's root through ion, when ion's shared quota is spent - is said to be
refused, and a shot of it is not drawn (2026-11-02).

**Phase 5c, learning to fly, is complete — 5 of 5 items** (2026-09-24; the fifth 2026-12-18):
checklists in every aircraft's data, ticking themselves on screen; lessons -
take-off, the circuit, climbs and descents, turns, stalls, and approach and
landing - for all seven classes, 42 lesson files, each flown by the book to
an empty debrief by every aeroplane whose figures give the speeds it names,
and each flown with a stated fault naming that fault and no other; and the
instructor, the AI pilot, demonstrating each and handing the controls over
and back with no step. Since 2026-11-28 the instructor is the
simulation's, not the tests' - every test that flies a demonstration or a
circuit flies it - and every lesson says how it is demonstrated, and
`glideslope_cli lesson` flies one - demonstrated, handed over, debriefed - and
a player chooses any of the 42 on the window client's lessons screen and
watches the server's instructor fly it in her own aircraft, stage by stage,
hand over and debrief it (protocol 22, `ASK_LESSON` and `LESSON`), every
one flown to the book on the server's ground, its heights judged on the
altimeter since 2026-11-29, and a flying boat's on water whose approach
and departure are clear of the ground at 20:1 since 2026-12-18 (her
circuit's final had flown into the ridge behind South Head; 15% of the places
sampled on 54 lakes among hills have none, and she is refused there), that place
found off the server's step loop and a flying boat settled afloat in its
steps, so that a lesson asked flies none of her steps there (2026-12-18); her own
flying after the hand-over is staged and judged by the server and shown as
her own debrief, apart from the demonstration's (protocol 23, 2026-11-29),
put back where her lesson began in every aeroplane's take-off, approach and
circuit test, the S.23's motor-wound flaps with them - and a state put
back or replayed carries her flap motor, and a client joining her is told
where her flaps are and begins them there (protocol 25, 2026-11-30), as
both clients now do taking her over or back (2026-12-01), and the window
client with its prediction let go of and on joining again (2026-12-02) - and
taking her over, the window client's stick starts at her levers and the
server holds her on them, not on the player's stick (2026-12-02), and on her
own brakes and STOVL selector, the stick's selector put at hers, so that an
F-35B taken over stays in her mode, converting back included (2026-12-03), and joining again starts the
stick at her levers too (2026-12-03), and taken over, her prediction begins
from her engines and flight controls as the server had them and flies her
levers until the first input since (protocol 28, `GIVEN_STATE`, 2026-12-05:
a C172P's first correction 0.3 mm, 24 mm without), her levers in it too, so
that the stick and prediction are put at them with no `WATCH` answered
(protocol 29, 2026-12-06), and joining an F-35B on her key under her law,
both clients fly her on what the server holds her on from her law's step
to their first input - the window's pitch within 0.035 degree under load
(2026-12-14), her held brakes and selector included, and the steps owed
counted from where the server counts them, her clocks' difference first
known within 12 steps of her law's (2026-12-15; the command-line
client's since 2026-12-17, counted from its stay's start before), from the
copy of her initiation the server heard first, the first lost (protocol 37,
2026-12-16), and joined again, from that session's own (2026-12-17); and
the command-line client's join on her levers counted from the asking they
answer, by its number (protocol 38, 2026-12-17), and the window's placed
-2 to 3 steps off quiet where it was a round trip behind, 25 to 28,
-25 to 21 beside a loaded machine, past the plan's 6 (2026-12-17), from
only an answer to an asking it sent (2026-12-18), her first correction
after joining said - 5 to 11 m, not yet a take-over's (2026-12-20), and
her steps owed counted from the word she is begun on, not at joining
seconds before, -1 steps off where a join read late was -23 (2026-12-20); the
command-line client's beside a loaded server counted from where the server
says it read her asking (protocol 40, 2026-12-18), -1 to 25 steps off where
it was -8 to 382, still past the plan's -12 to +7 in three of six runs; and
both clients' join under her law less the steps the server says it let slip
while it held her (protocol 41, 2026-12-20), 0 to 1 steps off with a giving
held 600 steps where they flew the 180 let slip, -180 and -179; and the
command-line client asking no levers counted from what the server says it
owed at her word and her round trip (protocol 42, 2026-12-21): within 6
steps on every quiet run and in 21 of 24 joins beside a loaded machine,
where it was -306 to +182, the three past it +12 (her own machine stalled),
-258 (the owed steps slipped after her word) and +8 (her own count flown
under load, by a rule since narrowed); after a stall before she is placed -
likely the whole machine stopping, which was not built - she has been
placed +12 late, on CI's runners too, and once +22 after a 997 ms pass,
past that bound, so the scene runs nightly only until seven nights pass or
the cause is named (2026-12-22) - in
every
aeroplane with flaps, said over their travel (protocol 26) (the Learjet's JSBSim table assertion there was her gear let
down into the ground, since stopped by the squat switch; and a gear let
down while she rests on her belly is held up, and comes down once she is
lifted clear, checked
in all 11 retracting aeroplanes - the F-35B, once thrown off her belly by
her airframe contacts' damping, and the Learjet, once tipped over, rest on
theirs since 2026-11-30; every aircraft set down on either wing tip settles,
each airframe contact damped for the mass it moves since 2026-12-01, the
C172P's tail strike since 2026-12-02, but the A320's tail strikes, within
the step's limit and kept for her early rotation; an aircraft set down at
rest on sloping ground starts tilted with it, not level, so that where she
comes to rest does not turn on her contacts' damping, 2026-12-02),
each of the 42 begun by a scripted player in the window client: 2 flown
through (a turn well, a turn badly), and 40 only begun - 20 s of a steady
hand, then handed to the AI; her client is told the loading the lesson
flies her at and predicts her at it from the hand-over (2026-11-29), and
each of her tanks' contents as she is handed over, so that a lesson begun
in the air is handed over as heavy on her client as on the server, within
3 lb (2026-11-30). The AI pilot takes off, flies the pattern, lands and
stops - on water, too, in the flying boat, and in moderate turbulence on
every gust seed on Linux and Windows (2026-11-04) - every one of the fourteen
upright on its wheels from the touch to the stop, the jets as the FAA lands
a jet. The J-3 Cub is landed in every crosswind up to her published 12 kt,
from either side, dry and wet - one instructor's "about 12 knots" in an
EAA Inspire article, accepted by the owner on 2026-10-30; Piper published
none (2026-10-29). The 747-400 is taught the approach since 2026-11-01, at
Boeing's published 153 kt, and lands within her limits, her flaps raised
after a take-off by her manoeuvre speeds; since 2026-11-02 she lands in gusts
on all eight seeds here, on Linux, as do the A320, Learjet 35A and Mosquito,
and since 2026-11-03 the F-15C, F-35B, C172P and C182, with the PA-28, and
the flying boat, since 2026-11-04 on all forty seeds on Linux and Windows
(named on macOS's seeds 18 and 32 alone, inside her limit), and
since 2026-11-04 the B-2A, on all forty seeds on Linux, an x86-64-v2 build
and Windows release. The 737-300
and 787-8 now land on all forty here but touch hard on one seed each on
Windows release, named on those seeds, and the 737-300 on macOS's 3 and
17 too. Since 2026-11-04 the A380 lands on all
forty seeds on Linux and an x86-64-v2 build, her power retarded at Airbus's
20 ft, and is named on Windows's seeds 3 and 7 and macOS's 5, 6, 31 and
37 alone; since 2026-11-05 no aeroplane is named whole. Since
2026-11-04 the J-3 Cub is wheel-landed in gusts and lands on thirty-nine
of forty seeds on Linux, named on seed 33 alone, where she touches at 387
ft/min in a 14 kt lull, and thirty-seven on Windows release, named on
seeds 8, 32 and 37, and thirty-six on macOS, named on seeds 9, 10, 30
and 40. The 747-400 is
taught the approach but not yet the take-off, climb or circuit (her speeds
are measured, not a book's). The F-22A is taught stalls and the approach
since 2026-11-02, with a stall figure measured from her model. Since
2026-11-04 her alpha is limited with her gear down (tuned, not sourced),
and her stall is measured at that limit as 14 CFR 25.103(a) has it:
114.1 KCAS. Before, it was 105.8, where she pitched up past her
stabilators; before that 90. At 1.3 times it she lands on the centreline
in calm air within 360 ft/min, and her measured landing is 8,400 ft. Her
stall recoveries and her rise after the touch pass without her name; her
speedbrake no longer lifts her (its lift was her flaps', copied). Her
stall watch, wet walking pace and wet crosswind roll-out (3.85 m from the
centreline, against 6.13 before, with her own roll-out rudder gains,
tuned) pass without her name. Since 2026-11-05 her flight controls are
fed her body's rotation, as rate gyros sense it, not the air's, and in
gusts she lands on twenty-eight of forty seeds on Linux (two before);
the twelve she does not are named seed by seed with their figures, and
she is judged on every other. On Windows release she lands
twenty-six, named on fourteen, and on macOS twenty-eight, named on
twelve. A stall begun at 1,000 ft is handed to the
recovery at the break, and every aeroplane taught a stall is handed over
above the ground there with full power at once (2026-11-04); left thirty
seconds stalled at idle there, eight reach the ground first, sinking at
4,800 to 9,100 ft/min, and that is no longer asked of them;
the Learjet cannot be rotated early since her stabilizer
was tied to her maintenance manual (a tail). See the log for 2026-09-22 to
2026-09-24, and later entries for what was fixed since (the F-35B's
circuit touching short, 2026-09-27; the fighters' rotation, 2026-09-26).

**Phase 6, client and server, is complete — 17 of 17 items.** A server flies
every aircraft, wherever on Earth, with AI aircraft of its own, and resolves
collisions. Clients join, are told what every aircraft is, stream their
inputs, predict their own aircraft and reconcile - once a pass, from the
newest update, so that a slow client keeps up, while every update is still
compared at its own step, by both clients (2026-10-24), the clocks'
difference taken from when each input was sent, so that glideslope_cli
stopped 3 s between flying and sending keeps its F-35B within four steps
(2026-10-24), and the windowed client the same (2026-10-28), a server's
slow start no longer owed and caught up after it, and one whose every
frame is held a second paced by each frame's words as one look, put right
by 7 m at worst beside 24 busy loops (2026-11-19), and one whose frames
are held two seconds holding its clocks' difference within two steps in
the pacing unit test (2026-11-21), and its clocks' difference held
against a sample now and then a step low, so that beside twice as many
busy loops as cores the STOVL selector's 95th percentile is 1 to 3 mm, not
0.87 m, and on Windows the paced test's 99th percentile is 7 mm, not the
half-metre to 1.1 m of words placed two steps off by its 15.6 ms timers
(2026-11-22). Under that load every word the STOVL client compares is put
right from, or superseded by a newer one, before a frame is drawn. The test
still failed 3 runs in 10 there: twice on its worst error after a real
server slip (6.7 and 17.4 m, its own open item), and once on an 8.9 s stall
of the machine (2026-11-22). After a slip a client no longer puts itself
right from a word older than one it already has, and in a run whose server
slips 5 to 20 steps every 8 s the words within 4 s after each slip it says it
made are held to 28 m, the rest to 5.6 m: twenty of twenty, idle and loaded;
the plain run keeps 5.6 m on every word (2026-11-25); the F-35B join
scenes hold the words after a slip their server says to 5.6 m plus her
own measured travel in a step for every step let slip since her law, with
slips of up to 100 steps built in one scene (43 m at worst there), and a joining client's
silence is counted from her answer, so a giving that takes longer than the
timeout no longer lets her go and gives her the aircraft twice (2026-12-20). A client whose
controls' layout - their names and order - is not its server's is refused
at the handshake, `WRONG_LAYOUT`, and says so by name, rather than let in to
have every input dropped or flown as another control; a control's range or
sense changed under the same name is not told apart (2026-11-27). A prediction
given a NaN as an input, or left with one by a step, is let go of and
started again from the server's word - but a NaN made inside one JSBSim
step from finite inputs still asserts in a debug build, and only
glideslope_cli's trap names it (the window client has the guard alone), and what made the one CI saw is unknown (2026-10-23) - and see the
others 100 ms in the past, over a reliable layer whose every parser is fuzzed. All of that
holds, within stated bounds, through 200 ms of latency with jitter and loss.
A server held up flies every input from the step due when it came and
catches up what it can, letting slip only what it cannot (2026-10-28): stopped
alone 3 s its client is within 0.5 to 1.5 m for 95 updates in 100 (was 15 m);
inputs name their step, and those that came in the stall are flown as far
apart as they were sent, the worst 0.9 to 1.4 m (was 2.6 to 4.7 m, 2026-11-17).
Held up so, a player's first input still keeps her trim and her prediction
agrees: the F-35B, C172P and F-22A within the first-input test's bounds,
every hold-up counted; each word is compared at the step flown under the
clocks' difference it maps to, and the 95th percentile is under 2 mm
(was a step's travel, 1.38 m, as the difference moved). The worst word is
still up to 2.76 m in debug and 6.9 m in release, and 0.6 to 1.6% of words
are over half a metre: when the difference rises, a server step maps to no
step here and is placed by the newest figure (2026-11-22).
The window client is held to the command-line client's bound by a test too:
in the C172P, flying a pilot's changing controls against a server at 0.6 of
real time and against one keeping it, every update is under 0.65 m. Main's
window client already did this; the test is new (2026-11-22).
On macOS the window-client tests on a server now run on Metal, and all 45
pass. Before, they asked for Vulkan and reported themselves skipped. The HUD
tick test on Metal skipped there when the live weather did not answer, not
for terrain; the HUD tests now fly recorded weather, and a test skipped on
macOS CI prints why (2026-11-28). A
warm-up server that times out now fails its test (2026-11-27).
The client with the window flies on a server and draws everyone. Four clients
on Windows and Linux have flown together with an AI Cessna, and a fifth was
refused. A player's aircraft is held trimmed until her first input, and
that input keeps the trim, every control as the server held it, her
prediction agreeing (2026-10-21); every one of the sixteen so held keeps
her height at 3,000 ft (2026-10-22); every aircraft is trimmed at every
loading at 1,000, 5,000 and 10,000 ft but where her book says she cannot fly
(2026-10-23; the Learjet 35A's own loading inside her limits since
2026-10-24), and a trim that fails is said in the server's log. An
aircraft started again after a flight begins her flight controls, her
engines and her integrators afresh: every one of the sixteen, started in
the air untrimmed, trimmed and with flaps out, standing, and after being
put back from another's state, has every flight-control component and
her height, pitch and roll as a fresh one's at the start and two seconds
on, all but two things left out by name - the S.23's wave, which reads
the clock, and the F-22A's g load at the start, 3e-6 of 164 g apart
(2026-12-01). Every
aircraft's own loading - what a player given none flies - is checked against
the weight and centre-of-gravity envelope her books publish: six inside
(the Learjet's and the J-3 Cub's moved inside on 2026-10-24), ten with none
public, each named. The server deploys as a systemd unit or a container image. Still
missing from multiplayer:
- choosing an aeroplane: a player flies what the server's plan flies;
- the lobby, the session, the weather and the terrain dataset: they are
  defined and do not yet travel;
- any limit on how often a client sends.
Each is a tail in `COMPLETION_PLAN.md`.

**Phase 7, the user/AI controller swap across the network, is complete - 8
of 8 items** (2026-09-25). A player hands their aircraft to the AI and takes
it back, rides along in any AI aircraft with its controls shown, and takes
one over, never another player's; both clients do it, and the network checks
hold the swaps within their bounds at 100 and 200 ms with jitter and loss.
What the client with the window shows of its own aircraft does not step at
a switch, at 20 fps and above. Left in tails: the window client's bounds
not yet seen passing on CI's windows-release. (A pressed during a take-over
waits for the server's answer since 2026-10-07.)

**Phase 8, the LLM copilot, is complete - 6 of 6 items** (2026-10-02).
Claude and ChatGPT turn words into flight plans the autopilot flies; the
copilot flies with a player, asked on the player's machine with the
player's key, and the server flies only the route it is sent, checked; each
AI aircraft, and each aircraft handed to the AI, is planned by the model
chosen for it, or none; a build check keeps the model from any control
surface; and a landing learnt by reinforcement learning lands the Cessna
172P on the centreline in a crosswind (its gate admits training's wind: 15
kt across, 15 ahead, 5 behind and 15 in all - since 2026-11-03 also 14.1
across with 5 behind, where it had touched short from the left, trained
there). Since 2026-11-04 the approach autopilot flies its approach, at the
policy's speed and judged by the stabilized gate, and the policy lands her
from 35 ft: the policy flown from the gate passed 500 ft up to 41 kt fast.
Since 2026-11-04 the C182 has one too, trained on from the 172P's, and
since 2026-11-05 lands from every corner of her gate in its nine winds,
15 kt from ahead among them (slipping in the flare, her nose 6 to 8
degrees left of the runway); since 2026-11-05 the
PA-28 has one, trained on from the C182's, and the J-3 Cub, trained on
from the PA-28's - nose up, 8.7 to 13.9 degrees, but under power, not
three-point with the throttle closed as the AI's lander touches her. Each
gate admits no more crosswind than her figures' demonstrated crosswind
(the Cub's 12 kt), and no more than training's 15. The learnt landing is offered for those four aircraft, by the CLI, to a player at its gate on a server (L in the window
client, told why when refused; since 2026-11-11 the first player on final starts
where her gate holds her thirty seconds, and each of the four, joined on
final in the window client and left alone, is still at it then - put on
final only in light wind, inside each aeroplane's measured limits (the owner's
ruling, 2026-11-11) - 15 kt ahead, 5 behind, and, started crabbed into the
wind since 2026-11-18, 8 across (the C172P 7, the Cub 6); the players after her start there too, each in her
turn, once the one ahead is three miles on or landed, gone around, off the
final or waited out - an AI aircraft on that final too, put there or its
plan landing there - her window showing why while she waits; held past the
bound by one over the start, she starts on final to another runway end there
whose wind her gate admits, and otherwise waits, told why (the server never
moves a person's aircraft: the owner's ruling, 2026-11-11); a
player the learnt landing stopped leaves the runway - 2026-11-11-a-172-joined-on-final-stays-at-the-gate,
2026-11-11-players-joining-on-final-take-turns-in-the-gate,
2026-11-11-players-turns-on-final-complete), and to an AI aircraft the server is told to
flying a plan that ends in a landing, which then taxis off the runway; a
landing goes around from a runway not clear (since 2026-10-08) - but a
copilot's route cannot end in one (a tail). A landing a model plans is
refused on a runway too short for the aircraft dry, wet, or as reported
contaminated - sized by the FAA's landing distance factors for its
condition code - and on one reported at nil braking (since 2026-10-29);
since 2026-10-31 every runway a model is shown says its condition, the
metres it has to land on and what the aircraft needs there. The five that
publish no landing distance are refused a runway shorter than their
measured landing (since 2026-11-02, the F-22A's included: 7,300 ft since 2026-11-03).
Since 2026-12-10 both models know a vertical landing:
an F-35B may be planned, or routed by her copilot, to land vertically on a
point, at a weight she hovers at (protocol 33). Sonnet 5.5, asked to land her
in the middle of Centennial Park, planned it, and the server landed her on
its point. Since 2026-12-11 a
point she cannot stop short of is flown past and come back to in the hover
at her 30 kt hover speed: Sonnet's plan to climb out at 250 kt to a waypoint
3.3 km short of it had flown her into the ground, pulled back at 115 kt.
Since 2026-12-11 too a copilot's answer ends in a landing the server
flies: Haiku 4.5, told to join a six-mile final for Sydney's 25, and both
models are told where the final approach begins. A route may be the
landing alone (protocol 35): Haiku's answer from 8 nm out, once refused for
having no waypoints, is flown straight in and landed.
Since 2026-12-10 both models know `flyover`, a waypoint flown over rather
than by (protocol 34): Haiku 4.5's copilot, told to fly over the Opera House
and turn there, marked it, and the Cessna passed 1 m from it.
Everything a model answered is recorded,
and CI flies it again with no key.

**Phase 10b, landing, go-around and the AI pilot, is complete - 44 of 44
items** (2026-11-05). Two closed on measured figures by the owner's rulings
on single-seed names and blocked items: the gusts, and the F-22A's
stall-figure tests. No aircraft and no loading is named in gusts. What
remains is a name on one seed on one platform, each with its figure, and
it fails "take her name off" if she passes it. Most of those are the
F-22A's: twelve of forty on Linux and macOS, fourteen on Windows. Her
touch scatters 1.7 times as widely as the F-15C's, and no sourced change
moves her past 70% of seeds
(2026-11-05-phase-10b-gust-items-close-on-measured-figures).

**Phase 11, traffic and separation, is complete - 15 of 15 items**
(2026-11-11). Three closed on measured figures under the owner's ruling of
2026-10-09 on blocked items: #351's 200 ft case (a person lining up under
an AI aircraft already at 200 ft; 171 of 225 pairs lose the minimum), a
hold out of her reach given up for her best height (every landplane coming
back behind a person who never leaves the circuit loses the minimum), and
short of fuel with nowhere to divert (all 15 lose the minimum to a person
who stays; every one is kept 657 ft or more from one who leaves). What
remains is a person's conflict, not an AI's: nothing makes a person leave
the circuit (2026-11-11-phase-11-complete). Every AI aircraft a
server runs is measured against every other, and in runs of every route
kind none comes within 500 ft and 1.5 nm of another. The kinds are planned,
the plan file, handed over holding its course, handed over in a spiral,
and handed over flying its copilot's route.

When one is handed over between two layers, the layers make room, one
climbing and one descending (2026-11-05). One handed over already inside
the minimum is judged from the hand-over (the owner's ruling, 2026-11-05):
it is out within 14 s and never under again, 12.5 s measured. A layer that cannot give the
room, held at its own limits, is treated like a person's aircraft: the
held middle follows it and keeps the minimum from it.

A wreck flown again near the start whose layer a joining player took while
it was a wreck is given the lowest free layer instead, by the join's rule:
1,000 ft from her in the test, 0 ft before
(2026-11-05-a-wreck-flown-again-is-kept-off-a-joining-players-layer).

Since 2026-11-05 two
AI aircraft going around to one runway are sequenced in the order they
went around, by the server's clock. The one behind offsets 1.5 nm right
of the centreline on her climb and flies her circuit 700 ft over the one
ahead. She extends her downwind until it has landed, by at most 2 nm,
and past that flies a racetrack. All 225 landplane pairs stayed 500 ft or
1.5 nm apart and both landed, in order. Without the sequencing all of the
first nine lost separation, the closest at 46 m
(2026-11-05-two-going-around-together-are-kept-apart-and-both-land).

Since 2026-11-05 the circuit gives way to an AI aircraft straight in
or departing, until she turns base. An approach closing on traffic ahead
goes around early, and a departure is held until the one going round is
clear of it. All 675 flights of every landplane pair, in three situations,
stayed 500 ft or 1.5 nm apart, the closest 541 ft within 1.5 nm, and landed
or departed in order. Without the hold or the early go-around they lost
separation, down to 0 ft at 667 m and 1 m
(2026-11-05-a-go-arounds-circuit-gives-way-to-a-straight-in-and-holds-a-departure).

Since 2026-11-05 a person's aircraft is in the sequence, judged by how she
flies, on the runway or its reciprocal. The circuit gives way to a person
straight in or departing; an AI departure behind a person in the circuit
goes once she is behind the threshold and going away; and an AI aircraft
behind a person who stays leaves the circuit after one racetrack for a hold
outside it, and comes back to land once the person is down. A person who
lines up under an AI aircraft already at 200 ft is not kept apart from her:
she lifts off within the minimum of her, the conflict hers. All 1,350 flights of every landplane
pair, in six situations, stayed 500 ft or 1.5 nm apart, the closest
541 ft within 1.5 nm; the one behind a person who stays left within 1,190 s, and a
departure behind a left-hand circuit was held at most 455 s
(2026-11-05-a-person-straight-in-departing-or-staying-in-the-circuit).
Since 2026-11-06 a person who flies 10 nm from the circuit loses her place,
and the AI holding behind her comes back and lands. Past 10 nm, a fast
person flying away down the approach passed the hold as the one behind
came down from it, in 12 pairs; dropped at 17 nm, every pair kept apart
and was down within 781 s. Short of fuel, an AI in a hold comes back to
land whatever (an F-22A behind a person's Cub had run her tanks dry). Over raised ground the AI climbs to her hold before setting off -
she had skipped it, leaving near her fix - and was never within 500 ft or
1.5 nm of the person while she did. A hold out of her reach is given up
for her best height, circling where she is; since 2026-11-11 she then
diverts to the nearest suitable runway the server knows within her fuel,
or, with none, comes back at once. An
AI 2 nm out or more breaks off for a person lined up and flies over her
climb, holding her upwind leg while the person climbs out: all 225
pairs kept apart. Under an AI already at 200 ft, 171 of 225 lose the
minimum, least 59 m and 0 ft: the item's stated shortfall
(2026-11-06-a-person-flying-away-and-the-climb-before-a-hold-on-raised-ground).
Since 2026-11-11 a racetrack is flown 1,000 ft over the ground of its
whole area, sized by her speed and height: every landplane following an
F-15C beside high ground past 8 nm stayed 884 ft or more over it. Held out
of her hold's reach, 14 landplanes diverted 25 nm to another runway and
landed, kept apart from the person (least 657 ft within 1.5 nm). The
F-22A, at her landing weight, has too little fuel to divert: she comes
down and back at once with priority and lands, but passes the person's
downwind 1,606 m off at 0 ft; every landplane coming back so behind a
person who never leaves the circuit loses the minimum - the person's
conflict, closed on its figures
(2026-11-11-a-hold-out-of-reach-diverts-and-a-racetrack-s-whole-ground).
Since then, with nowhere to divert she waits, and the server tells the
person in the circuit to leave it on its dead side (protocol 17,
`TRAFFIC_INSTRUCTION`, shown on her HUD); nothing makes her. Every
landplane is kept apart from a person who leaves (least 657 ft within 1.5
nm). If she stays, the AI goes when her fuel on landing would fall below
ten minutes
(2026-11-11-a-person-in-the-circuit-is-told-to-leave-it-for-an-ai-with-nowhere-to-divert).
Counted at what she burnt idling down to wait, the A320 and the A380 ran
dry short of the runway and the 787-8 and the B-2A on it; since then her
reserve, her way back and being short of fuel are counted at what she
burnt flying her circuit, and all 15 land with their reserve. All 15 lose the minimum to a person who
stays - the person's conflict
(2026-11-11-back-on-her-reserve-behind-a-person-who-stays-every-landplane-lands).

Since 2026-11-05 a take-off given no plan levels off at its height. It
leads the height by a tenth of her climb, and the autopilot holds it. The
A380 raises her flaps at Airbus's F and S speeds, worked from her model's
stalls. Before, she raised them under her clean stall and stalled into the
ground. All 15 landplanes taken off to 3,000 ft held it for ten minutes,
within 100 ft from two minutes on
(2026-11-05-a-take-off-with-no-plan-levels-off-and-holds-its-height).
Since 2026-11-06 the autopilot captures that height at 7 ft/min a foot,
not 3, so the last few feet no longer take minutes. Every landplane taken
off to 650 or 3,000 ft is within 2 ft of it from 64 s after the hand-over
at the latest. The Mosquito reaches 650 ft 32 s after the hand-over; she
used to take 167 s
(2026-11-06-a-take-off-with-no-plan-captures-its-height-promptly).
Since 2026-11-06, too, a take-off with no plan that reaches its lead with
its flap still out levels off there and cleans up level, at take-off
thrust. Taken off to 650 ft, the jets went 139 to 532 ft past it; now
every landplane is within 21 ft. The circuit tests ask the take-off for
650 ft, and a light aeroplane is joined to the circuit with the flap her
take-off left, which is up. Every aeroplane flies her downwind leg within
100 ft of circuit height
(2026-11-06-a-low-no-plan-height-is-levelled-at-and-the-circuit-joined-there).
Since 2026-11-06, too, ten landplanes carry their flap limit speeds (VFE),
and no AI take-off, level-off or clean-up flies a flap past its limit: 50
take-offs, each of the ten five ways. Five are from the aircraft's own
manuals and the A320's from her EASA type certificate data sheet; the
A380's are from Airbus's pilots' briefing, and the 737-300's, 747-400's
and 787-8's from secondary sources only, so the item stays open. Five
landplanes are named as having none to keep. Levelling off at 650 ft, the
747-400 flew 262 kt with flaps 20's 230 kt limit; now she is held 5 kt
under it. An AI take-off with no height given now ends at 1,000 ft, a
training flight's acceleration height, not 500
(2026-11-06-flap-limit-speeds-are-kept-and-the-default-take-off-height-is-1000-ft).

Since 2026-11-05 an AI take-off raises her gear on a second of positive
climb, with a plan or without; until then every planned flight cruised
with it down. All 11 landplanes whose gear retracts have it coming up
within 1.5 s of lift-off (1.0 s each) and are never within 5 kt of their
gear-extended speed with it out; the F-22A's, F-35B's and B-2A's limits
are not published, and 250 kt, the F-15C's, stands in. The 747-400's and F-22A's measured climb-away speeds rose to 175
and 230 kt, and the F-22A no longer overshoots a level-off; their
CBD-orbit plans were recorded again for the new speeds
(2026-11-05-an-ai-take-off-raises-her-gear-on-a-positive-rate).

Since 2026-11-11 the F-22A holds every speed a plan may ask of her again,
42 of 42 from 157 to 360 kt; from 2026-11-03 the nightly found her speed
hunting 10 kt round her tightest orbit at 197, 222 and 237 kt, her
autothrottle limit-cycling against her model's one-second throttle lag. The
autothrottle now leads by an aircraft's throttle lag, from its figures file
(only the F-22A gives one). Pull requests fly those three speeds; the rest
of her 42 are the nightly's
(2026-11-11-the-f22a-holds-every-plan-speed-again).

Since 2026-11-28 the window client is heard, and since 2027-01-01 every
sound is a recording - FlightGear's, each aircraft's own or one close to
it, played by the rules of the FlightGear sound file that plays it - but
her stall warning sounds at the angle her flight model's lift curve gives
at the certification rule's margin, not her own warning system's. Her
engines' recordings are pitched by the RPM or N1 her flight model reports, and are silent stopped; the wind rises with airspeed; her gear and
flap motors, touchdown - a landing in JSBSim heard from the step she
touches - and stall warning sound when they happen; other
aircraft on a server are panned by where they are and fade with distance,
at a fixed drive. Each aircraft's sounds are her own file, all sixteen
asserted; the tests play the mix on SDL's dummy audio driver
(2026-11-28-the-aircraft-heard).


## Gaps

Everything in `COMPLETION_PLAN.md`. The ones worth naming first, because they
are the risks the phase order is built around:

- **The F-35B's approach is the F-35A's, and her lift is set to fly it**
  (2026-10-30). She comes down at the A's published 13 degrees and about
  152 KCAS, from the Air Force's 2020 Eglin accident report. A Lockheed test
  pilot says the B lands like the A. Her flare now only closes her throttle.
  That took 1.6 times the lift of her wing's DATCOM slope. The factor is
  fitted to the accident report's figure, not derived: no number for her
  body's or chines' lift was found, and no F-35 stall speed is published to
  check her new 97 kt against. Her take-offs, plan speeds and landing
  distance were measured again, and four tests her new lift turned red
  were rebuilt or fixed, none loosened
  (docs/status/2026-10-30-the-f35b-flies-her-approach-at-the-f35s-13-degrees.md).
- **A side force in a beam wind is shaped by an argument, not a
  measurement** (2026-10-29). JSBSim made it in her plane of symmetry
  standing in a beam wind, and that put a J-3 Cub braked in a crosswind
  over. Now it is tapered by the cosine squared of her sideslip: to
  nothing standing in a beam wind, where her drag with sideslip pushes her
  across, and hardly at all in flight, where her figures stay as they were.
  The taper is chosen, not fitted to data. Only the Cub's broadside push is
  a cited figure. Crosswind slips get slightly easier, and spins and
  departures are not examined. The
  Cub no longer goes over braking in a crosswind where she does not in calm
  air.
- **The AI's roll-out holds the centreline in a crosswind that arrives, dry
  and wet** (2026-10-30). As 15 kt arrives
  across, every landplane the AI lands stays within 4.1 m of the centreline
  dry and wet (it was 12 to 21 m for the jets; the PA-28 15 m wet), and the
  two tail-wheel aeroplanes on runways sloping a degree up and down: the
  rudder steers by her track as well as her heading, a propeller
  aeroplane's flaps come up on the roll, a tail-wheel aeroplane's brakes
  wait for her tail wheel's weight and her steering brake does not fade at
  a crawl, and the Mosquito's tail is held up to 0.7 of her reference speed
  (her figures' data). The Mosquito, who went over braked dry and 9.9 m
  wet, rolls out within 3.4 m, and rolled up from rest in 15 kt across
  turns 5.8 degrees, not 59. Her real braking is not sourced. The
  Mosquito's measured landing distance is 5,700 ft (1,696 m, was 1,633).
- **The AI lands the J-3 Cub three-point** (2026-11-02), in calm air and
  in every crosswind to her 12 kt, dry and wet. In gusts she is still flown
  on to her main wheels. She is held off a foot over the runway, as the
  FAA's Airplane Flying Handbook (ch. 14, page 14-4) has it. Her nose comes
  up as she slows to the attitude she stands at, with no stall-margin limit
  on her incidence. She touches at 11.82 to 11.90 degrees, where she stands
  at 12.1, against a margin of 0.43 derived from her gear. Her tail wheel
  meets the runway 0.033 to 0.067 s after her first main wheel (the tests
  allow 0.1). Her wing passes its lift's peak, 12.5 degrees, only in her
  last foot: she touches stalled, from under a foot, at 14.0–14.3 degrees
  past her 12.5 peak. She touches
  at 114 to 125 ft/min (was 68), 363 m in, and stops 440 m in; her measured
  landing distance stays 1,500 ft. Her wing's measured section (NACA Report
  233) was tried and not kept: it put her stall at 37.6 kt against her
  manual's 31 to 35. Whether that 38 mph is indicated is an open point.
- **Restore settles what it cannot read.** It holds the aircraft at the captured
  state for two simulated seconds so JSBSim's hidden engine and actuator states
  converge; a restore is therefore not free. Reconciliation does not use it:
  it sets the aircraft's motion alone (`Aircraft::set_motion`), and the
  client's own engines and actuators, flown on the same inputs, stay as they
  are - setting it runs none of her flight-control components, which would
  each move a step with the clock stopped (2026-12-02).
- **Sixteen aircraft are checked, and the handling of those written here is
  estimated.** The Cessna 172P and 182S, the Piper PA-28-180 and the Piper
  J-3 Cub fly to their handbooks, the Airbus A320 and A380 and Boeing
  737-300, 747-400 and 787-8 to their airport-planning documents and type
  certificates - four figures each, none of them a landing - the Learjet 35A
  to its flight manual, the F-15C and F-22A to the Air Force's and the
  Department of Defense's figures, none of them below 30,000 ft but the
  F-15C's climbs, the F-35B and B-2A to the little published of them - the
  B-2A's speed, ceiling and range, and the F-35B's speed and range, for
  Lockheed Martin publishes no ceiling for any F-35 - the Mosquito FB Mk VI
  to its trials and Pilot's
  Notes, and the Short S.23 to Flight's figures: its take-offs from water,
  its speed and climb, and a draught measured off its drawing. The Cub's
  handbook is the thinnest: five figures, none with an altitude, one with a
  weight. The Mosquito's stability derivatives and inertias are estimates
  from its geometry - none were found measured - and its only take-off
  figure is the B Mk IV's. The A380's are the Boeing 747's, the nearest
  aircraft of its kind whose derivatives are published. A player's F-35B
  joins at a loading she asks for and converts, hovers and lands vertically
  through a server (2026-10-16), and the windowed client flies her at it
  (2026-10-22); her converting, jet-borne and hover laws are each side's own
  and agree, both changing stage on the same step, her predicted pitch within
  half a degree of the server's selected at any moment (2026-10-22); joining
  already selecting STOVL, her law is seeded in her prediction as the
  server's is (2026-10-21), her pitch trim included, her predicted pitch
  within 0.033 degree of the server's on every platform in two full CI
  runs (2026-10-29), the windowed client's law on the server's pitch trim
  too. A client joining while her law already flies
  her is told the whole of it and predicts her from it, mid-bank (2026-10-22);
  so is one taking her over or back in STOVL mode, an AI's F-35B planned
  at her vertical-landing loading (2026-10-22); taken back while the AI
  converts her back, she hovers or converts as her selector says, her
  predicted pitch within 0.030 degree of the server's in glideslope_cli
  (2026-12-04); the windowed client does not yet catch up on the law told.
  She flies
  30 kt backward in the hover (2026-10-20), her lift and pitching moment
  the same either side of 180 degrees; her lift past 90 degrees either way
  is lopsided and unsourced, chosen so that flight inside 90 degrees is
  untouched. Jet-borne her stick rolls her and, centred, holds her bank, as
  the VAAC Harrier's unified law does, and her pedals turn her heading
  (2026-10-21); the laws' figures are this model's - nothing published
  gives hers. Asked back to wing-borne flight she converts back from every
  jet-borne state at 1,700 ft within 120 s, her attitude lowered once her
  thrust is all aft, and converted back she is held at her height and 200
  KCAS until her pilot moves the stick, the pedals, the trim or the lever
  (2026-12-16). Wing-borne a person's stick asks a load factor, as a
  fly-by-wire law's does, and centred she holds her flight path for a
  minute within half a degree of level trimmed, 1.5 untrimmed and 1.25
  converted back and let go (2026-12-19); the law's state, and
  whether the server arms it, ride in every state update (protocol 39)
  (2026-12-17); through a server a STOVL law flies her on both ends or on
  neither at every word her prediction is put right from, at every one of
  her five loadings, but for up to two words just after the prediction
  makes hers, its selecting input not yet flown on the server (2026-12-19);
  at her full loading CI's macOS twice found one word in about 1,530 on
  one end alone past that, cause not named, so that loading's test runs
  nightly only (2026-12-22).
  Let go with no trim at 200 KCAS she is back on the path she had within
  10 s and holds it (2026-12-19). Her AI and autopilots still fly her
  stabilator directly; nothing holds her speed, so let go climbing she
  slows. Pulled full back under the law her angle of attack is held within
  a degree past her 31.5 degree lift peak, a limit derived from her model
  (the real B's full aft stick targets 33), at every speed she flies
  wing-borne, gear up and down - pulled from 400 KCAS down to the slowest
  she is flown level under her law (105 to 122 KCAS, not her 97 KCAS
  stall, which is flown under power with the law off), and zoomed out of
  her speed to 42 KCAS: 31.87 at worst in 108 pulls (2026-12-20). No CLAW limit past it, and no g limit beyond her stick's.
- **Terrain covers the whole Earth, streamed as it is flown over**
  (2026-12-24 and 12-25). Every whole-degree cell of the DEM is drawn where
  the eye can see it, and nothing coarser: a cell's own tile is the farthest
  terrain's. An eye flown from Sydney to Melbourne at 10,000 m and 2,500 m/s
  without waiting had terrain where it looked on every frame, and with its
  tiles bounded at 32 MiB they were let go behind it and held 33.5 MB at
  most (release builds, here; imagery off, so its streaming at speed is
  not shown). Shown only with the DEM's blocks already
  fetched: from cold they come one at a time, over kept connections, and a
  debug build waiting for each place once waited 43.5 s. Nothing collides
  with the drawn terrain: collision is always the DEM's.
- **The weather seen is a sketch of it.** Cloud decks are a sheet at the
  base and one at the top, over a disc 60 km across the station, with
  sides between them along each cloud's edge (since 2026-12-26): upright
  from the flat base, and since 2026-12-31 drawn in above 40% of the depth
  on a quarter circle, so a cloud's top is smaller than its base by the
  dome's depth all round (180 m on a 300 m deck); shaded from the base's
  grey to the top's white, and lit by nothing.
  They drift with the wind at their height (since 2026-12-25). Cumulonimbus
  (since 2026-12-26) towers to 2,700 m under the tropopause in cells about as
  wide as they are deep, and spreads there into an anvil that is over all of
  its tower and past it; but its towers are upright slabs, the anvil is
  not drawn spreading downwind, nothing flashes, and it rains under it
  only where it is the lowest deck.
  Since 2026-12-27 the sky blends as the air does: each report's sky is
  drawn at its share of the air - a new report over the flight's five
  minutes, and stations across their 20 km band - with the haze mixed by the
  same shares; but a deck fades sheet by sheet, so the frame moves ahead of
  the share (0.68 of the way at half), and the skies are not sorted among
  each other's sheets. Since 2026-12-28 the haze is lit by the terrain's
  fixed sun, north-west and 45 degrees up: brighter towards it, dimmer away,
  and the cloud base's grey under overcast, the same from every side; and
  since 2026-12-31 the sky behind the haze is lit the same way, per pixel,
  so the hazy ground and the sky meet in one colour at the skyline, and the
  sky round the sun is its scattered light, white. There is still no time
  of day, and the cloud's own sheets and sides are not lit. Rain and snow
  fall as streaks and flakes, since 2026-12-31 out to where one can still
  be seen in the frame - each thinned as it shrinks under a pixel, as Garg
  and Nayar (2007) have a drop, and the haze beyond it: 223 m in moderate
  rain, 82 m in snow, in a 240-line frame - but far off fewer of them than
  the air holds, each standing for many, and drawn 1.2 cm wide, not a
  drop's 2 mm. Since 2026-12-30 rain is seen from afar too: a shaft hangs
  below each edge of the lowest deck, as thick as the rain's intensity
  makes it (a quarter of what is behind hidden in light rain, four fifths
  in heavy). But an overcast deck has no edges, so no shafts; drizzle and
  snow have none; and a shaft is a hard-edged wall, the same thickness top
  to foot.
- **Thermals know only land from water.** Since 2027-01-01 none rises from
  open water, the sea or a lake in the Copernicus water body mask, and the
  sink between them thins with them, so over the open sea the air neither
  rises nor sinks. Over land they rise as strongly from a forest as from a
  sunlit field. A mask that arrives in flight steps the air, where the
  terrain's lift fades in. The terrain's lift is linear theory seen along the
  wind only, with no rotor. **Lee waves are trapped under a stable layer**
  (2027-01-01): where the forecast's temperatures and winds fit two of
  Scorer's layers that trap a wave, its train runs downwind of the terrain
  at the two-layer wavelength, worked out exactly, and is not upwind. Only
  the terrain within 32 km upwind makes it, the lowest kilometre's
  stability is not in the fit, and the wind's curvature is left out.
- **Weather is the nearer station's where asked for.** A server, or the
  window's flight on its own, given `--weather around` finds the stations within
  200 km of every aircraft (aviationweather.gov's `bbox=`), flies each
  place in the nearer's weather - blended across a 20 km band halfway
  between two, with no step in the wind - and tells every client each
  station, so that prediction flies the same air; a box that answers
  nothing keeps the stations flown, and a change mid-blend blends from the
  air then (2026-11-11). Given one `--weather` station, a flight or a
  server flies that station's weather everywhere. The AI's planners under
  the stations around them are told the runway their airport's nearest
  station reports wet or contaminated (2026-11-14), and a copilot, a
  hand-over's or a player's, the station nearest its aircraft as it is
  asked (2026-11-17). A client joining while
  the server's stations change is told the stations they blend from first,
  and the headless client flies the server's air to the last bit
  (2026-11-14); the window client now takes everything said of the air in
  the order said, into one air for the session (2026-11-18), and joining a
  real server after three changes of its stations flies the server's air to
  the last bit, a station's chain of reports blending into each other told
  whole (2026-11-21); a join of 32 stations each blending from several
  reports, more than the reliable layer puts on the wire at once, waits its
  turn behind the first 256 and is flown to the last bit too (2026-11-21).
  glideslope_cli has no weather of its own: it flies a
  server's, or none. On a server the server's weather travels and every
  client flies it - one joining mid-blend blended from the same weather -
  over the collision ground, its ridge and wave lift and all (2026-11-19);
  its DEM tiles fetched ahead and never waited for; where one end is still
  fetching a tile, the two differ by the lift there, a tail.
- **Summits are low in the DEM.** A 30 m grid does not hold a peak: at five
  surveyed summits the DEM is 8 to 35 m below the survey. Runway ends and
  coastlines are within the dataset's stated 4 m.
- **A landplane on water ditches, and nothing more.** It is stopped where it
  meets the water and held there; nothing of a ditching - the airframe
  striking the water, floating, sinking - is modelled.
- **The aeroplane is drawn in a livery of flat colours, its control surfaces
  moving and nothing else.** A model carries no texture: each aircraft's
  livery is a colour scheme of boxes painted over its materials'
  flat colours (2026-11-27). Its ailerons, elevators and rudder are cut from
  the mesh along hinge lines given in data and turned by what the flight
  model reports, on every aircraft but the B-2's rudder, named left out -
  another aircraft on a server too, by the deflections every state update
  carries, a half-degree byte each (2026-11-28). Propellers and undercarriage do not move: they are
  welded where the model has them, gear down. It is lit in the shader
  by the terrain's fixed sun, the light following each bank and each
  surface's turn with its mesh made once (2026-11-28). All the rest
  is tails in `COMPLETION_PLAN.md`. Where a model and its
  flight model disagree about the aeroplane, the disagreement is measured
  and each aircraft held to its own figure rather than made to vanish: the
  747-400's is the worst at 2.48 m, because JSBSim's has one main leg a side
  where the aeroplane has two. FlightGear has no Learjet of any mark, so
  the Learjet 35A's model is a glTF model from Sketchfab under CC-BY-4.0,
  which the owner provides by hand (docs/ASSETS.md). See the log.
- **Only runways OurAirports places are flat.** The collision ground under a
  runway is its own straight line between its ends' elevations, for the
  14,814 runways whose ends the pinned file places; the rest, mostly small
  strips with no position, are the DEM's, bumps and all. Where two
  runways' pavements overlap the ground is the mean of their lines, and
  each is pulled off its own by up to 0.61 m. See the log, 2026-10-01 and
  2026-10-06.
- **The DEM is not thread-safe.** One `world::Dem` caches tiles and blocks as it
  goes; whoever shares one between threads must lock it.

---

## The log

The log is `docs/status/`: one file per item, named by its date and the first
words of its title. `ls -r docs/status` lists it newest first. An item adds
its own file, so items do not conflict on one shared file; there is no index
to keep. The plan's detail as it stood on 2026-09-23 is
`docs/status/2026-09-23-detail-from-completion-plan.md`.

---

## Known risks

The four risks the phases were ordered around are all answered (re-read
2026-10-02, at the end of Phase 8):

- **JSBSim state set/resume** - answered in Phase 1, 2026-09-17: a restored
  instance tracks the original in every phase of flight ("State capture and
  set/resume"), and reconciliation sets the motion alone (Gaps, above).
- **The Cesium-to-SDL_GPU glue** - answered in Phase 2, 2026-09-18: Cesium
  Native draws the open-data terrain and imagery through SDL_GPU on every
  backend.
- **Reading the Copernicus DEM directly** - answered in Phase 2, 2026-09-18:
  the GeoTIFF reader is written here and held to surveyed runway ends and
  coastlines.
- **Runway surfaces** - decided 2026-10-01 (`REQUIREMENTS.md` section 9) and
  built: the collision ground under every runway OurAirports places is the
  runway's own line. What is left is in the plan's tails: runways that meet
  pulled off their lines, and Sydney's 16R not flat enough for every
  aeroplane.
