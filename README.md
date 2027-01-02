# Glideslope

**A multiplayer flight simulator over the real Earth.** Real flight dynamics
from JSBSim, flown in the wind and weather an airfield is reporting right now,
over real-world terrain streamed from the internet - and any aircraft can be
handed to an AI pilot mid-flight and taken back, without a jolt.

![A Cessna 172P in her livery, banking over Sydney Harbour, seen from behind, with the HUD and the open-data attribution on screen](docs/images/cessna-sydney-harbour.jpg)

*A Cessna 172P banking over Sydney Harbour, seen from behind. The terrain is
the Copernicus DEM with Sentinel-2 imagery on it - the scenery that needs no
account. Every picture on this page is a real frame written by the client's
`--shot` option, rendered headless on Vulkan, on 2027-01-01.*

- **Sixteen aircraft**, from a Piper Cub to an A380, a flying boat, a wartime
  Mosquito and four fast jets, each held by tests to its published figures,
  each drawn in a livery with its control surfaces moving.
- **Live weather.** The METAR and the winds aloft for an airfield set the wind,
  temperature and pressure; gusts, shear, turbulence, microbursts, thermals
  and lee waves are flown; cloud drifts with its wind, storm clouds tower, the
  sky blends from one report to the next, and rain falls to the visibility.
- **The whole Earth.** Terrain and imagery stream in wherever you fly, with no
  sign-up, and the world's buildings stand on it; or Cesium ion, or Google's
  Photorealistic 3D Tiles, with your own key.
- **Up to four players** on a server that owns every aircraft. Your own
  aircraft answers on the frame you move the stick; everyone else's moves
  smoothly.
- **AI pilots** that take over any aircraft and give it back - and a copilot
  you talk to: Claude or ChatGPT turns "take off, climb to 3,000 ft and orbit
  the CBD" into a flight plan, and the simulator's own autopilot flies it.
- **It teaches flying.** Checklists that tick themselves, and lessons for
  every class of aircraft, demonstrated by the AI pilot and ending in a
  debrief - never a score. Every light aircraft has a landing learnt by
  reinforcement learning.
- **Linux, Windows and macOS**, each a download that runs where it is
  unpacked - on Linux also one AppImage file for every distribution.

It is deliberately **not** a scored or competitive game: no leaderboards, no
replays that prove a result, no deterministic simulation.

## Download

**[Get the latest release](https://github.com/GavinMGlynn/glideslope/releases/latest)**
for Windows, Linux or an Apple-silicon Mac. Unpack it and run `glideslope`:
nothing is installed, and no account is needed. The
**[player's guide](docs/GUIDE.md)** has the first ten minutes and every
control. The downloads are not signed, so Windows and macOS may warn you; what
each says is in [`docs/RELEASES.md`](docs/RELEASES.md).

> **Status, 2027-01-02.** 1.0.0 is the first release. **508 of the 523 items**
> of the [completion plan](docs/COMPLETION_PLAN.md) are ticked, each against a
> named verification. Of the 15 left, two are postponed for want of an Apple
> account and public hosting, and the rest wait on clean nightly or CI runs.
> The biggest gaps, named first: **the F-35B's approach is the F-35A's**, her
> lift fitted to an accident report's figure; **the Cessna 172, 182 and Cub
> fall short of their handbooks' ceilings**, and the F-15C stalls at 110 knots
> against her manual's 100; **nothing stops you flying into an AI aircraft**;
> at speed the ground can arrive late ahead of you; on Windows the game can
> crash as it closes; and **no public server is running**.
> The [release notes](docs/releases/1.0.0.md#what-it-does-not-do-yet) list the
> rest, and [`docs/PROJECT_STATUS.md`](docs/PROJECT_STATUS.md) is the single
> source of truth.

---

## Gallery

| | |
|---|---|
| ![Riding along in an AI-flown Cessna on a server, following the coast north](docs/images/server-ride-along-ai.jpg) | ![An F-22A Raptor seen from ahead over the Blue Mountains at 4,800 ft](docs/images/f22-blue-mountains.jpg) |
| **On a server, riding along with the AI.** A client joined a local server and rode along in one of its four AI aircraft, flying up the coast at 2,900 ft. The HUD says *FLYING AI* and shows the stick and throttle as the AI moves them; press T to take it over. | **An F-22A over the Blue Mountains**, seen from ahead at Mach 0.5. Fast jets get Mach on the HUD; aircraft with retracting gear and speedbrakes show them. |
| ![Google Photorealistic 3D Tiles: Sydney's CBD and the Opera House across the harbour](docs/images/google-photorealistic-sydney.jpg) | ![The Short S.23 Empire flying boat afloat in Rose Bay](docs/images/empire-flying-boat-rose-bay.jpg) |
| **Google's Photorealistic 3D Tiles**, with the owner's own key: Sydney's CBD and the Opera House across the harbour, Google's attribution on screen. Whatever is drawn, the aircraft still meets the open DEM. | **The Short S.23 Empire flying boat afloat in Rose Bay.** Water is where the DEM's water mask puts it: the S.23 takes off from and alights on it, and a landplane ditches. |
| ![Taranaki under a METAR of broken cloud at 1,500 ft and light rain](docs/images/taranaki-rain.jpg) | ![A METAR's cumulonimbus over Sydney airport, its deck seen from beneath](docs/images/cumulonimbus-tower.jpg) |
| **Weather you can see.** Taranaki, New Zealand, under a METAR of 6 km visibility, light rain and broken cloud at 1,500 ft: the cloud's base, its depth, the haze and the rain come from the report. | **A storm cloud.** A METAR's CB at 4,500 ft west of Sydney airport, over the airport: the cloud drawn from the report's layers, its deck seen from beneath and still blocky where its sides meet. |
| ![The take-off checklist on screen, items ticking themselves, at Sydney airport](docs/images/checklist-take-off.jpg) | ![The view from a Boeing 737-300's cockpit over Sydney at 2,200 ft](docs/images/737-cockpit-view.jpg) |
| **Checklists that tick themselves.** The Cessna's take-off checklist, standing at Sydney airport: items the aircraft shows done are ticked (X); the rest wait to be flown, or for the pilot to confirm what the simulation cannot see. | **From the cockpit of a 737-300** at 2,200 ft over Sydney's north shore. The HUD's SPEEDBRAKE line is the lever a pilot works from a key, a stick button or a quadrant. |
| ![A de Havilland Mosquito FB Mk VI seen from the orbit camera over Sydney airport](docs/images/mosquito-orbit-view.jpg) | ![A Learjet 35A in her livery over Botany Bay](docs/images/learjet-over-botany-bay.jpg) |
| **A Mosquito FB Mk VI**, from the free orbit camera, over Sydney airport. Its flight model was written for this project from its 1943-44 trials and Pilot's Notes. | **The Learjet 35A over Botany Bay.** FlightGear has no Learjet; hers is a CC BY model from Sketchfab, in a livery of this project's own. |
| ![Sydney's centre with the world's buildings standing on the open terrain, Sydney Tower among them, their credit on screen](docs/images/buildings-sydney.jpg) | |
| **Sydney's centre on the open scenery**, with no account: Overture's buildings - OpenStreetMap's, and the footprints satellite surveys found - standing on the terrain, their credit on screen with its own. They are seen, never collided with. | |

What the frames also show, honestly: the imagery blurs close to the ground;
the look is a simulator's instruments over flat-shaded models in liveries of
this project's own - no cockpit interiors, no airline markings; and the
storm cloud's sides are blocky.

---

## Features

Grouped as in [`docs/FEATURES.md`](docs/FEATURES.md), the menu. **Done** means
every item of the plan beneath it is ticked with its verification; **in
progress** means much of it runs and the missing part is named.

### Flying

| Feature | State |
|---|---|
| Real flight dynamics, six degrees of freedom | In progress - the Cessna 172, the Cessna 182 and the Cub fall short of their handbooks' ceilings; the F-15C stalls at 110 knots against her manual's 100; the F-35B hovers, lands vertically and takes off short, flying the F-35A's published approach |
| Wind and turbulence | **Done** |
| Wind that shears and gusts, as the report gives | **Done** |
| Live weather from the airfield's report | **Done** - a server's air blends between its stations' reports as a flight crosses them |
| Thermals, ridge lift, lee waves, microbursts | In progress - thermals rise only from land, and lee waves are trapped under a stable layer at Scorer's wavelength; no rotor beneath them |
| Weather you can see - cloud, haze, rain | **Done** - cloud drifts and has depth, cumulonimbus towers into an anvil, the sky blends between reports, the haze is lit by the sun, and rain is drawn out to the visibility |
| A choice of sixteen aircraft | **Done** - all sixteen drawn, each in her livery with her control surfaces moving; on a server you choose as you join |
| The aircraft heard | **Done** - each aircraft's engines, wind, gear, flaps, touchdown and stall warning, each a recording: FlightGear's, of her own type or one close to it |
| Joysticks, HOTAS and yokes | **Done** - F1 shows every key, axis and button and what it does |
| A head-up display | **Done** - its horizon line lies on the drawn horizon |
| Views: cockpit, ahead, behind, sides, above, free orbit | **Done** |

### The world

| Feature | State |
|---|---|
| Anywhere on Earth | In progress - terrain over the whole Earth, streamed as you fly; at speed the ground can arrive late ahead of you |
| Real terrain and imagery with no account | **Done** |
| The world's buildings, with no account | **Done** - within 4 km of you; seen, never collided with |
| Cesium ion scenery, with your own token | **Done** |
| Google photorealistic cities, with your own key | **Done** |
| The scenery's makers credited on screen | **Done** |
| Every runway in the world smooth to roll on | In progress - where two runways meet at different slopes, each still pulls the other's surface up to two-thirds of a metre off its line |

### Learning to fly

| Feature | State |
|---|---|
| Checklists for every aircraft, ticking themselves | **Done** |
| Lessons - take-off, circuit, climbs, turns, stalls, landing - for each of seven classes, with a debrief | In progress - 42 lessons fly, a player flies them herself; the Learjet's take-off lesson cannot catch an early rotation, and now and then a turns lesson flown well is debriefed to hold the bank steadier |
| An instructor who demonstrates, then hands over | In progress - some stall demonstrations lose more height than the lesson allows |
| A flying boat taught on a lake among hills | In progress - refused, and told why, where no lane is clear of the hills: 15% of the places sampled on 54 such lakes, and everywhere on seven narrow ones, Como among them |

### AI pilots

| Feature | State |
|---|---|
| An autopilot: heading, altitude, airspeed, climb rate | **Done** |
| Flight plans: routes of waypoints, ending in a landing | **Done** |
| See who is flying, and the controls as they move | **Done** |
| Hand over the controls and take them back | **Done** |
| Ride along in an AI aircraft, then take it over | In progress - once, in testing, a take-over of another player's aircraft was not refused, and why is not known |
| AI traffic that keeps flying with nobody connected | In progress - AI aircraft land, taxi off and park, go around and are sequenced with people straight in; nothing stops you flying into an AI aircraft |
| A copilot you talk to, and a different model on each AI aircraft | In progress - Claude and ChatGPT plan routes, landings and vertical landings and change them as the flight goes, and the autopilot flies them; in one test of the windowed client the copilot has not yet been seen to answer |
| Pilots that learned to fly (learnt landings) | In progress - the Cessna 172 and 182, the PA-28 and the Cub each land by a policy trained by reinforcement learning, handed over on final with L; the Cub's touches nose up with some power on, not three-point at idle |

### Flying together

| Feature | State |
|---|---|
| Up to four players | In progress - four machines have flown together; an old fault not yet shown gone on Windows |
| The same air for everyone | In progress - everyone flies the same wind, gusts, shear and thermals; on a server the air does not yet rise over hills |
| Controls that answer immediately (prediction) | In progress - the windowed client does not smooth the server's corrections, and after a long frame or behind a slow server it can be put right by metres |
| Crashes cost a flight, not the session | **Done** |
| Leaving does not crash the aircraft | **Done** |
| Run your own server - terminal dashboard, or a window | **Done** |
| A public server to join | Postponed - it needs public hosting |

### The platform

| Feature | State |
|---|---|
| Linux (both families), Windows x64, Apple-silicon macOS | **Done** |
| One download per platform that runs in place | **Done** |
| One Linux download for every distribution | **Done** - an AppImage, run by CI on stock Ubuntu 24.04 and Rocky Linux 9 |
| A signed, notarised Mac download | Postponed - it needs an Apple developer account |

---

## What's coming

Nothing below has a date.

- **Tests coming back.** Tests moved to the nightly run return to pull
  requests once each has seven clean nights.
- **Postponed**, until there is an Apple account and hosting for them: a signed
  and notarised Mac download, and a public server anyone can join.
- **The gaps above**, and whatever
  [issues](https://github.com/GavinMGlynn/glideslope/issues) turn up.

---

## The aircraft

Each is a JSBSim flight model held by tests to published figures before it is
offered. Where JSBSim had no model, one was written for this project from the
published documents, every number cited. Visual models are FlightGear's, each
licence checked, but the Learjet's, from Sketchfab.

| Aircraft | Class | Notable |
|---|---|---|
| Piper J-3 Cub | Light aircraft | The slowest in the hangar; the AI lands her three-point; a learnt landing |
| Cessna 172P Skyhawk | Light aircraft | The reference aircraft: its rated 160 hp, eleven handbook figures, the selftest, and the first landing learnt by reinforcement learning |
| Piper PA-28-180 Cherokee | Light aircraft | Flies to its handbook; a learnt landing |
| Cessna 182S Skylane | Light aircraft | Flies to its handbook but for its ceiling, which it falls short of; a learnt landing from every corner of its gate in nine winds |
| Short S.23 Empire | Flying boat | Takes off from and alights on the sea and lakes, in gusts without skipping; held to *Flight*'s figures of 1936 |
| de Havilland Mosquito FB Mk VI | Second World War | Written here from its 1943-44 A&AEE trials and Pilot's Notes; fourteen figures |
| Gates Learjet 35A | Business jet | Written here from its flight manual and NASA's Learjet 23 measurements; drawn from a CC BY model |
| Airbus A320 | Airliner | Airport-planning document and type certificate |
| Boeing 737-300 | Airliner | Airport-planning document and type certificate; reverse thrust |
| Boeing 747-400 | Airliner | Landed by the AI at Boeing's published approach speed |
| Boeing 787-8 | Airliner | Airport-planning document and type certificate |
| Airbus A380-841 | Airliner | Written here from Airbus's and the certifying authorities' documents |
| McDonnell Douglas F-15C Eagle | Fighter | Held to the Air Force's figures: Mach, climb, ceiling, turn rate |
| Lockheed Martin F-22A Raptor | Fighter | Held to the Department of Defense's figures |
| Lockheed Martin F-35B Lightning II | Fighter | Written here from what is published; her lift system hovers and lands her vertically, and she lands on her power |
| Northrop Grumman B-2A Spirit | Bomber | Written here from what is published, and no more |

```sh
glideslope_cli aircraft            # list them
glideslope_cli figures mosquito-fb6  # fly one's published figures, and check each
```

---

## How it works

```mermaid
flowchart LR
    subgraph Client["Client (each player)"]
        In[Stick, HOTAS, keyboard] --> Pred[Own aircraft, predicted<br/>JSBSim at 120 Hz]
        Pred --> Draw[SDL_GPU renderer<br/>Cesium Native terrain, HUD]
        Others[Other aircraft,<br/>interpolated 100 ms behind] --> Draw
        Cop[Copilot: Claude / ChatGPT<br/>player's own key] -. route only .-> Net
    end
    In -- inputs, sent redundantly --> Net{{Encrypted UDP<br/>Noise_IK, libsodium}}
    Net --> Srv
    subgraph Srv["Server - owns every aircraft"]
        Sim[JSBSim instance + controller<br/>per aircraft, 120 Hz]
        AI[AI pilot: autopilot,<br/>flight plans] --> Sim
        DEM[(Collision terrain:<br/>open Copernicus DEM)] --> Sim
        Wx[Weather: METARs + winds aloft<br/>the same air everywhere] --> Sim
    end
    Srv -- state --> Pred
    Srv -- state --> Others
```

- **The simulation steps at a fixed 120 Hz; the picture does not.** Frames
  interpolate between physics states, so how an aircraft flies does not
  depend on the frame rate. The simulation links nothing that draws, reads a
  device or plays sound, and the build refuses it if it tries.
- **The server owns every aircraft.** An aircraft is a JSBSim instance plus a
  controller, and a controller is either a person's input or an AI pilot - so
  handing an aircraft to the AI, or taking one over, is a controller swap and
  nothing more. Clients send inputs, never state.
- **Prediction and reconciliation.** Each client flies its own aircraft ahead
  of the server and reconciles against it; other aircraft are drawn 100 ms in
  the past. JSBSim is floating point and machines differ, so the drift is
  measured and bounded, not treated as a bug.
- **One ground for everyone.** Collision is always the open Copernicus DEM at a
  pinned version, with every runway's own surface laid into it, never the mesh
  being drawn - so the server and every client agree on where the ground is,
  whether you are looking at open data, Cesium ion or Google. How far the drawn
  terrain sits from it is measured per provider, not assumed.
- **Double precision, Earth-centred.** World positions are 64-bit ECEF; floats
  exist only relative to the camera, at a floating origin, with reversed-Z
  depth.
- **The transport** is `Noise_IK_25519_ChaChaPoly_BLAKE2b` over UDP with
  libsodium, inherited from the author's earlier racing game, *gearstick*, under
  its own magic value - and written up byte for byte in
  [`docs/TRANSPORT.md`](docs/TRANSPORT.md), including what it does not claim,
  so a third party can write a client from the document alone (a test does).
  The parsers of what arrives from the network are fuzzed, those it names
  excepted; every message the server accepts is named with its
  defence in [`docs/THREATS.md`](docs/THREATS.md).
- **The LLM plans; the controllers fly.** A language model can produce only a
  flight plan and autopilot modes, checked by the build - what the copilot's
  code can see, open and link. Nothing a model says reaches a control surface
  any other way. The player's key stays on the player's machine; the server
  receives only the route, checks it, and flies it.

---

## The scale of it

Figures taken from the repository on **2027-01-02**, as 1.0.0 was made ready.
The first commit was on 2026-09-17.

| | |
|---|---|
| Commits | **2,175** (`git rev-list --count HEAD`) |
| Pull requests merged | **456** (`gh pr list --state merged`) |
| First-party code | **~286,200 lines**: `src/` 102,800, `tests/` 162,000, `tools/` 21,400 (`wc -l` of tracked files; `ext/` excluded) |
| Tests | **2,588** registered with ctest on Linux debug: unit tests and scripted end-to-end scenarios - rendered frames read back, servers and clients in separate processes, packages unpacked and run in stock containers |
| Completion plan | **508 of 523** items ticked, in 23 phases (`docs/COMPLETION_PLAN.md`) |
| CI, on every pull request | Ubuntu (debug, release), Rocky Linux 9, macOS 15 (debug, release), Windows (MSVC debug and release, clang-cl) - plus cross-platform flight agreement, the server's container image, and the packages run in stock containers. A nightly run repeats the multi-process tests and sweeps every aeroplane's landing through gusts |
| Living documents | ~79,800 lines across `docs/`, one status file for each item landed |
| Aircraft, lessons | 16 aircraft, all drawn; a checklist for each, nine phases of flight; 42 lessons across 7 classes |

Some of the discipline behind those numbers (see [`CLAUDE.md`](CLAUDE.md)):
warnings are errors in every build type, `-Wconversion` included; tests are
named as sentences stating the fact they pin; a test nobody has seen fail is
not trusted, so a check is broken on purpose and seen to fail before it is
believed; `glideslope_cli selftest` flies a fixed five-minute input log and
prints a state hash that must not move.

---

## Getting started

To play, [download a release](https://github.com/GavinMGlynn/glideslope/releases/latest)
and follow the [player's guide](docs/GUIDE.md). To build it from source (a
compiler's and CMake's versions are in [`CONTRIBUTING.md`](CONTRIBUTING.md)):

```sh
git clone --recurse-submodules https://github.com/GavinMGlynn/glideslope.git
cd glideslope
cmake --preset linux-release      # or linux-debug, macos-*, windows-*
cmake --build --preset linux-release
ctest --preset linux-release
cpack --preset linux-release      # a package; macos-release, windows-release
tools/make_appimage.sh build/linux-release/glideslope-*-linux-x86_64.tar.gz   # Linux's as one file
```

The first configure builds Cesium Native's dependencies through vcpkg: most of
an hour, once, then cached. On Linux it needs Perl's `IPC::Cmd`, NASM, make,
autoconf, autoconf-archive, automake and libtool. In WSL, cap the parallelism
(`cmake --build --preset linux-debug -j8`).

**Fly:**

```sh
glideslope                                   # the Cessna, over Sydney airport
glideslope --weather YSSY                    # in Sydney airport's weather, now
glideslope --aircraft f22 --view behind      # the F-22, from outside (V cycles views)
glideslope --aircraft short_s23 --on-ground --at -33.866,151.262,0
                                             # the flying boat, afloat in Rose Bay
glideslope --plan sydney-harbour             # the AI flies a tour of the harbour
glideslope --checklist take-off --on-ground --at -33.9461,151.1772,0
glideslope --terrain google                  # Google's 3D Tiles (needs a key)
glideslope --buildings off                   # the open scenery without its buildings
```

In flight, **F1** shows every control (`--show-help` starts with it on), **A**
hands the aircraft to the AI and takes it back, **V** steps through the views,
and **M** chooses which model plans for your aircraft once it is handed over.
On a server, **L** hands a light aircraft on final - two miles out, lined up,
at its approach speed with full flap - to its learnt landing, and if it
cannot the HUD says why; **A** takes it back.

**The flying controls.** On the keyboard the arrow keys are the stick, **Z**
and **X** the rudder, **Page Up** and **Page Down** the throttle, **,** and
**.** the mixture, **[** and **]** the propeller, **;** and **'** the
speedbrakes (in and out), **/** and **\\** the reverse thrust (raised and
stowed), **F** and **R** the flaps (down and up a notch, a third at a press),
**G** the landing gear (down or up), and **B** holds the brakes. A joystick or HOTAS works as
`data/input/bindings.txt` says - the flaps are a stick's sixth axis and
buttons 1 and 2, or a quadrant's fourth lever, buttons 1 and 2 and its hat;
on a throttle quadrant the speedbrake is the last lever, pulled back to open
them, and buttons 13 and 14 of a stick or a quadrant close and open them a
quarter at a press; button 15 of either holds full reverse thrust.

![F1 in the client: every key, and every stick and throttle-quadrant axis and button, with what it does](docs/images/controls-help-f1.jpg)

*F1 (or `--show-help`): the controls help, listing the keys and the stick's
and the quadrant's axes and buttons from `bindings.txt`, over the cockpit
view. A frame written by `--shot`, headless on Vulkan.*

**Fly together:**

```sh
glideslope_server                            # prints its public key; dashboard in the terminal
glideslope_server --window                   # or in a window; --headless for neither
glideslope --server HOST 47801 --server-key KEY
glideslope --server HOST 47801 --server-key KEY --ride-along
                                             # ride in an AI aircraft; T takes it over
```

A server runs four AI aircraft by default (`--ai N`) for up to four players
(`--players N`). `deploy/` holds a systemd unit and a Dockerfile.

**The command line,** with nothing presentational linked:

```sh
glideslope_cli selftest                      # a five-minute flight, and its hash
glideslope_cli figures c172p                 # fly the Cessna's handbook figures
glideslope_cli height -33.9461 151.1772      # the ground's height, from the DEM
glideslope_cli weather YSSY                  # the METAR and winds aloft now
glideslope_cli land c172p --learnt --crosswind 10
                                             # the learnt landing, in a crosswind
```

### Keys are optional, and yours

Everything above works with no account. To use the commercial scenery or a
language model, put **your own** key in a file in glideslope's config
directory - `~/.config/glideslope/` on Linux, `~/Library/Application
Support/glideslope/` on macOS, `%APPDATA%\glideslope\` on Windows - or in the
environment variable beside it:

| File | Environment | For |
|---|---|---|
| `cesium-ion-token` | `GLIDESLOPE_CESIUM_ION_TOKEN` | Cesium ion terrain and imagery (and Google's tiles through ion) |
| `google-maps-key` | `GLIDESLOPE_GOOGLE_MAPS_KEY` | Google Photorealistic 3D Tiles |
| `anthropic-key` | `GLIDESLOPE_ANTHROPIC_KEY` | Claude as copilot or planner |
| `openai-key` | `GLIDESLOPE_OPENAI_KEY` | ChatGPT as copilot or planner |

No key or token ships with the simulator, and none is ever in this repository.
Tests that need one report themselves skipped without it - and CI replays the
models' recorded answers, so the copilot is tested with no key at all.

---

## Taking part

Bug reports, fixes and ideas are welcome: [`CONTRIBUTING.md`](CONTRIBUTING.md)
says how to build, test and send a change. Report a security problem privately,
as [`SECURITY.md`](SECURITY.md) says.

## The documents

- [`docs/GUIDE.md`](docs/GUIDE.md) - the player's guide: the first ten minutes,
  every control, and what to do when something goes wrong.
- [`docs/REQUIREMENTS.md`](docs/REQUIREMENTS.md) - the design, and every
  decision made about it, closed and open.
- [`docs/FEATURES.md`](docs/FEATURES.md) - the menu, at the altitude of "what
  would the player notice", including what is deliberately left out.
- [`docs/COMPLETION_PLAN.md`](docs/COMPLETION_PLAN.md) - the road to done, in
  phases, each item with its verification.
- [`docs/PROJECT_STATUS.md`](docs/PROJECT_STATUS.md) - what works today, the
  gaps named first; `docs/status/` is the log, one file an item, newest first.
- [`docs/TRANSPORT.md`](docs/TRANSPORT.md) - the wire protocol, byte for byte.
- [`docs/THREATS.md`](docs/THREATS.md) - every message the server accepts, and
  its defence.
- [`docs/ASSETS.md`](docs/ASSETS.md) - where every piece of third-party data
  comes from, and its terms.
- [`docs/RELEASES.md`](docs/RELEASES.md) - what each download is, and what
  each operating system will say of it.

---

## Credits and data

- **Flight dynamics:** [JSBSim](https://github.com/JSBSim-Team/jsbsim), LGPL-2.1;
  the models derived from it remain under its licence.
- **Visual models:** [FlightGear](https://www.flightgear.org/)'s aircraft, each
  licence recorded in [`docs/ASSETS.md`](docs/ASSETS.md); and the Learjet 35A's:
  This work is based on "Bombardier Learjet 35A" (https://sketchfab.com/3d-models/bombardier-learjet-35a-c0af95a623734d7aba3ca13ce508975f)
  by mudkipz321 (https://sketchfab.com/mudkipz321) licensed under CC-BY-4.0
  (http://creativecommons.org/licenses/by/4.0/) - changed: its exterior only,
  with fewer triangles and flat colours.
- **Terrain streaming and rendering:** [Cesium Native](https://github.com/CesiumGS/cesium-native),
  Apache-2.0; windowing, input, GPU and sound through [SDL3](https://libsdl.org/).
- **Elevation and collision terrain:** produced using Copernicus WorldDEM-30 ©
  DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided
  under COPERNICUS by the European Union and ESA; all rights reserved. The
  organisations in charge of the Copernicus programme by law or by delegation
  do not incur any liability for any use of the Copernicus WorldDEM-30.
- **Geoid:** EGM2008, through GeographicLib's grid.
- **Imagery:** Sentinel-2 cloudless - <https://s2maps.eu> by EOX IT Services
  GmbH (Contains modified Copernicus Sentinel data 2016), under CC BY 4.0.
- **Buildings:** (c) OpenStreetMap contributors, Overture Maps Foundation, under
  the ODbL.
- **Sounds:** FlightGear's recordings, each source and licence recorded in
  [`docs/ASSETS.md`](docs/ASSETS.md).
- **Runways:** [OurAirports](https://ourairports.com/data/).
- **Weather:** METARs from aviationweather.gov, NOAA's Aviation Weather Center;
  winds aloft by [Open-Meteo.com](https://open-meteo.com/), under CC BY 4.0.
- **Optional scenery:** Cesium ion and Google Photorealistic 3D Tiles, under
  their providers' terms with the user's own key; their attribution is drawn on
  screen whenever they are.
- **Copilot:** Anthropic's Claude and OpenAI's ChatGPT, with the user's own key.

Every source's terms are in [`docs/ASSETS.md`](docs/ASSETS.md) -
`licenses/ASSETS.md` in a package, with every linked library's licence beside it.

## Licence

GPL-3.0-or-later. See [LICENSE](LICENSE). Third-party data - terrain, imagery,
weather and aircraft models - is under its own terms, recorded in
[`docs/ASSETS.md`](docs/ASSETS.md).
