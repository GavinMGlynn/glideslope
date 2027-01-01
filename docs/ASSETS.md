# Assets

**What this file is.** Where every piece of third-party data this project uses
comes from, which version, and under what terms — aircraft models, terrain,
imagery, weather data, fonts and sound. The code licence (GPL-3.0-or-later) does
not cover any of it; each source's own terms do.

**Thirty-four things are used: Cessna 172P and 182S, Piper PA-28-180 and J-3
Cub, Airbus A320, Boeing 737-300, 747-400 and 787-8, McDonnell Douglas F-15C,
Lockheed Martin F-22A and Short S.23 flight models derived from JSBSim's, those
eleven aircraft's published figures - handbooks for the light aircraft,
airport-planning documents and type certificates for the airliners, the
Air Force's and the Department of Defense's for the fighters, Flight
magazine's for the S.23 - the Airbus
A380's documents and the Boeing 747's published derivatives and the
Learjet 35A's flight manual and NASA's measurements of the Learjet 23, and
what is published of the F-35B and the B-2A (for flight models written
here), the Mosquito FB Mk VI's trials
and Pilot's Notes (for a flight model written here), the Copernicus DEM, the
EGM2008 geoid grid, EOX's Sentinel-2 cloudless imagery, Overture Maps
Foundation's buildings, METARs from
aviationweather.gov, winds aloft from Open-Meteo and OurAirports' runways** - the DEM, the geoid, the imagery, the buildings and the runways fetched
as they are needed, the weather when it is asked for, with one recorded
response of each weather service committed for the tests, and **eight
aircraft visual models from FlightGear's aircraft**, converted from their
pinned sources and committed, and **28 of FlightGear's recordings** for the
aircraft's sounds, committed as fetched. No font is used or fetched yet.

## The rule

An asset is recorded here **in the commit that first uses it**, with its source,
its pinned version (a commit, a dataset release, or a URL plus SHA-256), its
licence, and the attribution text it requires. Terms are quoted from the source
at that point, not paraphrased from memory.

## In use

### The Cessna 172P flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/c172p/c172p.xml`, `engine/prop_75in2f.xml`, `engine/eng_io320.xml` |
| Changes | Made by `tools/make_c172p.py`, whose docstring lists each change and the published figure it answers: the propeller's power and thrust coefficients, zero-lift drag and drag with angle of attack, the lift curve up to the stall, and flap lift. The engine file is unchanged. |
| In the repository | `assets/jsbsim/`, as the script makes it; a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |
| Where it goes | Copied at configure time into `data/jsbsim/` beside the programs, in the build tree and in every package |

The model file's own header says: "This model was created using publicly
available data, publicly available technical reports, textbooks, and guesses.
It contains no proprietary or restricted data. If this model has been validated
at all, it would be only to the extent that it seems to "fly right", and that it
possibly complies with published, publicly known, performance data (maximum
speed, endurance, etc.). Thus, this model is meant for educational and
entertainment purposes only."

### The Cessna 172P's published figures

| | |
| --- | --- |
| Source | Cessna Model 172P Pilot's Operating Handbook, 12 May 1981 (the Island Enterprises reprint): section 1 specifications, section 2 powerplant limitations, figures 3-1, 5-1, 5-3, 5-5, 5-6 and 5-8 |
| Source, the landing distance | The 1985 Model 172P Pilot's Operating Handbook, section 1, Landing Performance, total distance over a 50 ft obstacle 1280 ft, and figure 5-11, as copied at <https://tx435.cap.gov/media/cms/C172PPOHwoSupplements_0A69C5AA130B9.pdf>, SHA-256 `4d17d416aa9b8a3ec69ed07b988c88399a8ab1b0015148063248040ae5c06bb4` (the 1981 printing above was not to hand) |
| In the repository | `assets/figures/c172p.xml`: individual numbers, each with its section or figure, not the handbook's text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Cessna 182S flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/c182/c182.xml`, `engine/prop_81in2v.xml`, `engine/engIO540AB1A5.xml` |
| Changes | Made by `tools/make_c182.py`, whose docstring lists each change and why: the handbook's empty weight, seats and tanks; flaps to 38 degrees; main wheels that no longer castor; the lift curve for the stalls; the elevator's and incidence drag; a stopped engine's friction; the propeller's thrust at low advance ratio. The engine file is unchanged. |
| In the repository | `assets/jsbsim/`, as the script makes it; a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Cessna 182S's published figures

| | |
| --- | --- |
| Source | Cessna Model 182S Skylane Information Manual, P/N 182SIM, 1997 (the Pilot's Operating Handbook of 3 February 1997 with revision 4 of 1 November 2001), page ii and figures 3-1, 5-1, 5-4, 5-6, 5-7 and 5-9, as copied at <http://tssflyingclub.org/documents/C182S_POH.pdf>; FAA type certificate data sheet 3A13, revision 66, section XIII, for the static rpm and the flaps' travel |
| Source, the landing distance | The same manual's section 1, Landing Performance, total distance over 50 ft obstacle 1350 ft, as copied at <http://tssflyingclub.org/documents/C182S_POH.pdf>, SHA-256 `6f8ecc3cda71ca2bc0f9a913872cae7c64789396c42c5683cee45dbce52d4897` |
| In the repository | `assets/figures/c182.xml`: individual numbers, each with its page or figure, not the handbook's text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Piper PA-28-180 Cherokee flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/pa28/pa28.xml`, `engine/engIO360C.xml`, and `engine/prop_75in2f.xml` for its propeller |
| Changes | Made by `tools/make_pa28.py`, whose docstring lists each change and why: the handbook's empty weight, seats and tanks; flaps at 10, 25 and 40 degrees; main wheels that no longer castor; a fixed-pitch 76 in propeller in place of the model's constant-speed one, with its power and thrust at low advance ratio; the 172's gear springs and dampers; the stabilator's moment and lift; the lift curve and flap lift for the stalls; induced drag with ground effect; zero-lift and gear drag; the FAA's mixture curve on the engine, and a float carburettor. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/pa28/pa28.xml`, `engine/engIO360C.xml`, `engine/prop_pa28_76in.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Piper PA-28-180 Cherokee's published figures

| | |
| --- | --- |
| Source | Piper Cherokee 180 "E" Owner's Handbook, P/N 753 806, issued October 1969, revised January 1974, sections I, III and V, as copied at <https://www.coyoteflight.com/resources/Aircraft_Manuals/Piper_PA-28-180E.pdf>; the Airplane Flight Manual, Model PA-28-180, FAA approved 3 August 1962, revision 4, for the calibrated stalling speeds, as copied at <https://www.nehemiahaviation.com/files/pa28flightmanual.pdf>; FAA type certificate data sheet 2A13, revision 64, section III, for the static rpm; for the flap the stall recovery raises to, 25 degrees, the Cherokee handbooks' climb-out setting (no Cherokee handbook gives a balked-landing flap): the "E" handbook's section III, take-off, and the PA-28-140 Cherokee 140 Owner's Handbook, section III, take-off, "Lower the flaps to 25° (second notch)", as copied at <https://data.ntsb.gov/Docket/Document/docBLOB?ID=19048562&FileExtension=pdf&FileName=PA-28-140+Perf+and+charts-Rel.pdf>; and, as corroboration only, Middle Georgia State University's Warrior PA-28-161 Pilot's Checklist (2025), "Balked landing, go-around: maximum power, flaps 25°", at <https://www.mga.edu/aviation/knight-flight/aircraft-information-procedures/docs/Warrior_Checklist.pdf> |
| Source, the landing distance | The same handbook's section I, Performance, landing roll over 50-ft barrier 1150 ft, as copied at <https://www.coyoteflight.com/resources/Aircraft_Manuals/Piper_PA-28-180E.pdf>, SHA-256 `ae20fb9a8a8d88ff0638313d9dd1051519f904de54f05e50be5ec89fd318b2e9` |
| In the repository | `assets/figures/pa28.xml`: individual numbers, each with its section, not the handbook's text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Piper J-3 Cub flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/J3Cub/J3Cub.xml`, with its `Engines/Continental A-65-8.xml`, `Engines/CM7445 MCCauley.xml` and `Systems/Conventional Controls.xml` |
| Changes | Made by `tools/make_j3cub.py`, whose docstring lists each change and why: the files renamed, without spaces; the booklet's empty weight and the type certificate's seats, baggage and tank; the type certificate's elevator travel; the airframe's drag at zero lift and a light aircraft's induced drag; the engine's rpm limit; and the propeller's diameter and tables. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/j3cub/j3cub.xml`, `aircraft/j3cub/Systems/conventional-controls.xml`, `engine/engA65-8.xml`, `engine/prop_j3cub_74in.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Piper J-3 Cub's published figures

| | |
| --- | --- |
| Source | Piper's Owner's Manual for the J3C-65 (undated; a Wag-Aero reproduction), pages 11, 12, 41 and 47, as copied at <https://stpeteair.org/wp-content/uploads/cub_owners_manual.pdf>; Piper's booklet "How to Fly a Piper Cub" (1945), page 12, as copied at <https://home.adelphi.edu/~allendon/fly_a_cub.pdf>; FAA Aircraft Specification A-691, revision 34, section IV and propeller item 2, for the static rpm, the stations and the elevator's travel |
| In the repository | `assets/figures/j3cub.xml`: individual numbers, each with its page, not the manual's text |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Airbus A320 flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/A320/A320.xml`, `engine/CFM56_5.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_a320.py` with `tools/airliner.py`, whose docstrings list each change and why: made the A320-214, with the CFM56-5B4's 27,000 lb; weights, tanks and payload; the pitch stiffness; the drag, rebuilt as induced and flap drag, with a Mach drag rise and a windmilling engine's drag; the gear's drag; ground effect and the lift with the take-off flaps; ground spoilers that take the lift off on the runway, as JSBSim's 737's do; the engines' thrust with height and speed. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/a320/a320.xml`, `engine/CFM56-5B4.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Airbus A320's published figures

| | |
| --- | --- |
| Source | Airbus, A320 Aircraft Characteristics - Airport and Maintenance Planning, June 2024 edition, figure 3-3-1-991-005-A01, as published at <https://www.aircraft.airbus.com/sites/g/files/jlcbta126/files/2025-01/AC_A320_0624.pdf>; Airbus, Getting to Grips with Aircraft Performance, January 2002, page 155, as copied at <https://skybrary.aero/sites/default/files/bookshelf/2263.pdf>; FAA type certificate data sheet A28NM, revision 42, as copied at <https://downloads.regulations.gov/FAA-2021-0799-0001/attachment_3.pdf>, for the Mmo and ceiling; FAA type certificate data sheet E37NE, for the CFM56-5B4's rating |
| Source, the landing distance | Airbus, A320 Aircraft Characteristics, revision of 15 July 2025, figure 3-4-1-991-005-A01 (page 3-4-1 2), Landing Field Length - ISA Conditions, CFM56, read at 64,500 kg at sea level, as published at <https://www.aircraft.airbus.com/sites/g/files/jlcbta126/files/2025-07/AC_A320_20250715.pdf>, SHA-256 `e1abcf7d7819eba09477416d16a85f244aede1cbe8ff3bb7b5d87772da9f0473` |
| In the repository | `assets/figures/a320.xml`: individual numbers, each with its table or figure, not the documents' text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Boeing 737-300 flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/737/737.xml`, `engine/CFM56.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_737_300.py` with `tools/airliner.py`, whose docstrings list each change and why: no network sockets; weights, tanks and payload; flaps in degrees, the leading edge devices and the flaps' drag; a Mach drag rise and a windmilling engine's drag; braking friction; the engines' thrust with height and speed, and no bleed. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/737-300/737-300.xml`, `engine/CFM56-3B1.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | The airframe file's own header names the GPL (`licenseName="GPL (General Public License)"`, with no version), and the modified file remains under it - this project's licence, GPL-3.0-or-later, whose text ships as `LICENSE`. The engine files are LGPL-2.1, as the JSBSim repository; they remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Boeing 737-300's published figures

| | |
| --- | --- |
| Source | Boeing, 737 Airplane Characteristics for Airport Planning, D6-58325-6 revision E, November 2023, table 2.1.6 and figure 3.3.11, as published at <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/737CL_REV_E.pdf>; FAA type certificate data sheet A16WE, as copied at <http://www.b737.org.uk/a16we.pdf>; the cruise Mach from EUROCONTROL's Aircraft Performance Database, <https://learningzone.eurocontrol.int/ilp/customs/ATCPFDB/details.aspx?ICAO=B733>, a secondary source, Boeing publishing none |
| Source, the landing distance | The same document's revision D, March 2023, figure 3.4.10, page 3-41, F.A.R. Landing Runway Length Requirements - Flaps 40: Model 737-300, as published at <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/737CL_REVD.pdf>, SHA-256 `087392d04c7e62aef8c5b0e37c42af697e58716612c92a34d662d6c2d28cb88e` |
| In the repository | `assets/figures/737-300.xml`: individual numbers, each with its table or figure, not the documents' text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Boeing 747-400 flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/B747/B747.xml`, `engine/GE-CF6-80C2-B1F.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_747_400.py` with `tools/airliner.py`, whose docstrings list each change and why: weights, tanks and payload; the nose gear's spring; a Mach drag rise and a windmilling engine's drag; braking friction; the engines' thrust with height and speed. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/747-400/747-400.xml`, `engine/CF6-80C2B1F.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Boeing 747-400's published figures

| | |
| --- | --- |
| Source | Boeing, 747-400 Airplane Characteristics for Airport Planning, D6-58326-1 revision F, December 2024, table 2.1.1 and figures 3.2.1 and 3.3.1, as published at <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/747-400_Rev_F.pdf>; FAA type certificate data sheet A20WE, revision 58, as published at <https://www.boeing.com/content/dam/boeing/v2/airports/7478-airport-comp/A20WE.pdf> |
| Source, the landing distance | The same document's figure 3.4.2, page 3-36, F.A.R. Landing Runway Length Requirements - Flaps 30, as published at the address above, SHA-256 `9dd5baf00f3b9e5fdaa0bdf25425e1e65c9c6ee440d5b5c547956f95ccacef08` |
| In the repository | `assets/figures/747-400.xml`: individual numbers, each with its table or figure, not the documents' text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Boeing 787-8 flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/787-8/787-8.xml`, `engine/trent_1000.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_787_8.py` with `tools/airliner.py`, whose docstrings list each change and why: the lift, with a wing of its aspect ratio's slope and the slats; the span, the induced, zero-lift and flap drag; the rudder's command; a Mach drag rise and a windmilling engine's drag; braking friction; the engines' thrust with height and speed, and no bleed. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/787-8/787-8.xml`, `engine/Trent1000.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The Boeing 787-8's published figures

| | |
| --- | --- |
| Source | Boeing, 787 Airplane Characteristics for Airport Planning, D6-58333 revision O, February 2023, table 2.1.1 and figures 3.2.1 and 3.3.1, as published at <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/787.pdf>; FAA type certificate data sheet T00021SE, revision 32, from the FAA's regulatory and guidance library as archived by the Internet Archive; Boeing's own 787-8 page, as archived, for the cruise Mach |
| Source, the landing distance | The same document's figure 3.4.1, page 3-29, FAA/EASA Landing Runway Length Requirements - Flaps 30, as published at the address above, SHA-256 `e7d740457ffb81e1db8f83774ae08ac16607d1224c16544c6dca3bb0a1b16ef5` |
| In the repository | `assets/figures/787-8.xml`: individual numbers, each with its table or figure, not the documents' text or charts |
| Use | The checks the flight model is held to; see `docs/status/` |

### The McDonnell Douglas F-15C Eagle flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/f15/f15.xml`, `engine/F100-PW-229.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_f15c.py` with `tools/fighter.py` and `tools/airliner.py`, whose docstrings list each change and why: the F-15C's weights, fuel and stores; lift and drag across the Mach range, and the drag past the flow separating; the F100-PW-220's thrust, its afterburner lit above 0.99, and its thrust with speed and height, fitted to the Standard Aircraft Characteristics' charts; and its centre of gravity, with the aerodynamic reference point, moved aft until the main wheels are 15 degrees behind it (Raymer's tipback angle), which brings its nose wheel off within 7 knots of T.O. 1F-15A-1's figure A3-6 (<https://archive.org/details/f-15-manual>, the flight manual recorded below for the checklists); and four airframe contacts either side of its keel, measured from its visual model by `tools/ground.py`, so that landed wheels-up it rests on its belly rather than rocking tip to tip; and its pitching moment with alpha scaled, and its stabilator's lift set, to the derivatives NASA TM-4604 gives for the F-15 on its approach from the NASA Dryden F-15 simulator's database - Cm-alpha -0.0021, CL-delta 0.005 and Cm-delta -0.0072 a degree (the report prints -0.00072, a dropped zero by the tail arm it implies) at 8 degrees of alpha, the pitching moment's scale limited to the approach and a larger share of the pinned table's kept past 24 degrees (Corda, Stephenson, Burcham and Curry, *Dynamic Ground Effects Flight Test of an F-15 Aircraft*, 1994, page 8, <https://ntrs.nasa.gov/api/citations/19950005778/downloads/19950005778.pdf>, a work of the United States government).; and its lift from 16 to 40 degrees the flight data of the 3/8-scale F-15 drop model, and past 40 its own scaled to meet them (NASA TN D-8052, *Summary of Flight Tests to Determine the Spin and Controllability Characteristics of a Remotely Piloted, Large-Scale (3/8) Fighter Airplane Model*, 1976, figures 12 and 13, <https://ntrs.nasa.gov/api/citations/19760010068/downloads/19760010068.pdf>, SHA-256 `f6499ee5f3c55a5141dad7e9f3965ad820748250018a6ec95521dd65a14e6a60`, a work of the United States government). |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/f15c/f15c.xml`, `engine/F100-PW-220.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | LGPL-2.1, as the JSBSim repository - the model files name no licence of their own; the modified files remain under it, and its text ships as `licenses/JSBSim.txt` |

### The McDonnell Douglas F-15C Eagle's published figures

| | |
| --- | --- |
| Source | United States Air Force, Standard Aircraft Characteristics, F-15C Eagle (220 engine), AFG 2 volume 1 addendum 61, February 1992 (performance basis: the contractor's June 1986 status), pages 4 to 6 (69 to 74 of 228), as scanned in the collection at <http://alternatewars.com/SAC/F-15C_Eagle_SAC_-_February_1992.pdf>, read through the Internet Archive. A work of the United States government |
| Source, the approach speed | The F-15's flight manual, T.O. 1F-15A-1 for the F-15A/B/C/D, appendix A part 8, figure A8-1, Landing Approach Speed (change 4; dated 23 August 1985; data basis flight test): the speed at 21 units of angle of attack by gross weight, flaps up and down, read at 36,946 lb on the flaps-up line as 160 KCAS. As scanned at <https://archive.org/details/f-15-manual>, the file `F15 Manual.pdf` (346,737,081 bytes, SHA-256 `ba3a5942ac9efd48837a760e42d97aacba0b39ccd58b8dd2c7d9a0b5f98caa87`), its page A8-3. Its section VI, "Stalls", is why there is no published stall speed: at full aft stick the angle of attack settles at 45 units or above with the airspeed 100 knots or less |
| Source, the take-off speed | The same manual's figure A3-6, Nosewheel Lift-off Speed/Takeoff Speed (sheet 1, change 4; without conformal tanks, full flaps, gear down): the normal take-off at military thrust, 128/141 KCAS at 35,000 lb and 129/142 at 40,000, so 141.4 at 36,946 lb; made flaps-up by figure A8-1's ratio of flaps-up to flaps-down approach speed at that weight, 160.5 to 147.0, to 154.4. Its maximum performance take-off's nosewheel lift-off speeds, 91.5, 100.1 and 110.7 at the three loadings, are what a test holds the model's to |
| Source, the landing distance | The same manual's figure A8-3, page A8-6, Landing Distance, maximum anti-skid braking (change 4; 23 August 1985; data basis flight test): total distance over a 50 ft obstacle at 36,946 lb, sea level, standard day, zero wind, dry - about 4,200 ft. Read from the same item's text PDF, <https://archive.org/download/f-15-manual/F15%20Manual_text.pdf>, SHA-256 `9978c3220bef95b0b6bc091b1ede6423c6d67b9af8a66394068b158344646c7c`, its page A8-6 |
| In the repository | `assets/figures/f15c.xml`: individual numbers, each with its page, not the document's text or charts. `tools/make_f15c.py` names the page 6 chart its thrust and drag are fitted to, not the numbers read from it |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Lockheed Martin F-22A Raptor flight model, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/f22/f22.xml`, `engine/F119-PW-1.xml`, `engine/direct.xml` |
| Changes | Made by `tools/make_f22.py` with `tools/fighter.py` and `tools/airliner.py`, whose docstrings list each change and why: control surfaces that move; military power at 0.99; the F-22's weights, fuel and missiles; lift, drag and the tail's moment across the Mach range; the pitch loop's gains scheduled on the tail's moment, and the roll stick shaped; the F119's thrust, and its thrust with speed and height. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/f22/f22.xml`, `engine/F119-PW-100.xml`, `engine/direct.xml`); a test fails if they differ |
| Licence | The airframe file's own header names the GPL (`licenseName="GPL (General Public License)"`, with no version), and the modified file remains under it - this project's licence, GPL-3.0-or-later, whose text ships as `LICENSE`. The engine files are LGPL-2.1, as the JSBSim repository; they remain under it, and its text ships as `licenses/JSBSim.txt` |

The airframe file's header says: "This model was created using data that is,
or has been, publically available by means of technical reports, textbooks,
image graphs or published code. This aircraft description file is in no way
related to the manufacturer of the real aircraft."

### The Lockheed Martin F-22A Raptor's published figures

| | |
| --- | --- |
| Source | Department of Defense, Selected Acquisition Report (RCS: DD-A&T(Q&A)823-265), F-22, as of 31 December 2010, its performance characteristics' "Demonstrated Performance", from the Washington Headquarters Services' FOIA reading room (<https://www.esd.whs.mil/Portals/54/Documents/FOID/Reading%20Room/Selected_Acquisition_Reports/FY_2010_SARS/F-22-SAR-25_DEC_2010.pdf>), read through the Internet Archive; the United States Air Force's F-22 Raptor, AIM-120 AMRAAM and AIM-9 Sidewinder fact sheets (<https://www.af.mil/About-Us/Fact-Sheets/Display/Article/104506/f-22-raptor/>, `.../104576/aim-120-amraam/`, `.../104557/aim-9-sidewinder/`), read through the Internet Archive; Lockheed Martin's release of 18 November 2002 on the F/A-22's clearance to Mach 2, as reproduced at <https://www.f-16.net/f-22-news-article1660.html>. Works of the United States government, and one company release, from which only facts are taken |
| In the repository | `assets/figures/f22.xml`: individual numbers, each with its source, not the documents' text |
| Read for a landing distance, which it does not give | United States Air Force, AFMAN 11-2F-22A volume 1, F-22A Aircrew Training, 12 April 2019, as attached to solicitation FA5000-21-R-0002 (attachment J-3) at <https://imlive.s3.amazonaws.com/Federal%20Government/ID223416910344658250221549312076561244467/Attachment%20J-3%20F22%20AFM.pdf>, SHA-256 `c466ee14b49373648e02c25dd1814aec5b7cfe7f773f41f2226aa0bcbbbb7c37`, read on 2026-10-13; volume 3, her operations procedures, refused the download. Her flight manual, T.O. 1F-22A-1, is not published |
| Use | The checks the flight model is held to; see `docs/status/` |

### The Short S.23 Empire flying boat, derived from JSBSim's

| | |
| --- | --- |
| Source | `ext/jsbsim`, JSBSim-Team/jsbsim at `v1.3.1` (`3b25f25`): `aircraft/Short_S23/Short_S23.xml` and its `Systems/` (`datcom_aero.xml`, `electrical.xml`, `engines.xml`, `flaps.xml`, `fuel-system.xml`, `Short_S23-hydrodynamics.xml`, `take-off-ap.xml`); `engine/eng_PegasusXc.xml` and `engine/prop_deHavilland5000.xml`; and JSBSim's shared `systems/hydrodynamics.xml`, `systems/hydrodynamic-planing-floats.xml` and `systems/sperry-a2-autopilot.xml` - Anders Gidenstam's model of the S.23 and its hull's and floats' hydrodynamics |
| Changes | Made by `tools/make_short_s23.py`, whose docstring lists each change and why: the model named `short_s23`; keel and float skids that meet land and not water; the drag's factor, 1.23 to 1.9; the airscrews' pitch levers the way round glideslope's propeller control is; a flap selector for glideslope's flap control; eighteen declarations JSBSim warned of, removed; and the hull's hydrodynamics a planing hull's - Savitsky's lift at its centre of pressure, the afterbody planing past its keel's angle, the water's added mass damping heave and pitch, and the buoyancy faded out above the water (sources below). The shared systems, the engine and the airscrew are copied unchanged. |
| In the repository | `assets/jsbsim/`, as the script makes it (`aircraft/short_s23/`, `engine/eng_PegasusXc.xml`, `engine/prop_deHavilland5000.xml`, `systems/`); a test fails if they differ |
| Licence | The airframe, its systems but the aerodynamics, the engine, the airscrew and `sperry-a2-autopilot.xml` each name the GPL, "version 2 of the License, or (at your option) any later version" (the airscrew's, "GPL license version 2 or later"), Copyright (C) 2008 - 2023 Anders Gidenstam; they are used under this project's licence, GPL-3.0-or-later, whose text ships as `LICENSE`, and the modified files remain under it. `hydrodynamics.xml` and `hydrodynamic-planing-floats.xml` name the LGPL, "version 2.1 of the License, or (at your option) any later version", and remain under it; its text ships as `licenses/JSBSim.txt`. `datcom_aero.xml`, generated by Datcom+, names no licence of its own and is used as the JSBSim repository distributes it, under its LGPL-2.1; it keeps the United States Air Force's disclaimer for public release in its header. |

### The Short S.23's hull: what its planing is from

| Document | Where, and its SHA-256 | What is taken |
| --- | --- | --- |
| NACA ARR 3F30 (Wartime Report L-306), Benson and Klein, *The Effect of Dead Rise upon the High-Angle Porpoising Characteristics of Two Planing Surfaces in Tandem*, June 1943 | <https://ntrs.nasa.gov/api/citations/19930092489/downloads/19930092489.pdf>, SHA-256 `00095a2ba1b51d4014ba5b2fdfa57299be0902c6875247ca7fa9e3c0fdcee87d`. A work of the United States government | A hull as two planing surfaces in tandem, the afterbody's keel inclined to the forebody's; the upper trim limit, high-angle porpoising, where the trim brings the afterbody into the water: so her afterbody planes, on its own lift, past its keel's angle |
| NACA TN 923, Benson, *Piloting of Flying Boats with Special Reference to Porpoising and Skipping*, 1943 | <https://ntrs.nasa.gov/api/citations/19930081652/downloads/19930081652.pdf>, SHA-256 `933755a130cb6eac96e1277d06d399c14ab052db5ee9b23a791126e56fbc3a3a`. A work of the United States government | The stable range of trim on the step, its lower limit about 4.5 degrees at 50 kt for the Navy's boats; the trim "held within the stable range"; skipping where the trim at contact reaches that of the afterbody's keel horizontal - what the lander's hold of her trim on the step is bounded by |
| Savitsky, *Hydrodynamic Design of Planing Hulls*, Marine Technology 1(4), pp. 71-95, SNAME, October 1964 | Paywalled at SNAME (OnePetro), not pinned | The dynamic term of its planing lift, 0.012 lambda^0.5 tau^1.1 - its hydrostatic term, 0.0055 lambda^2.5 tau^1.1 / C_V^2, is left to the model's buoyancy table (docs/PROJECT_STATUS.md, 2026-10-14) - and its centre of pressure, lambda b (0.75 - 1 / (5.21 C_V^2 / lambda^2 + 2.39)) forward of the trailing edge |
| FAA-H-8083-23, *Seaplane, Skiplane, and Float/Ski Equipped Helicopter Operations Handbook*, 2004, part 1 of 4 (chapters 1 to 5) | A copy at <https://www.seaplanescenics.com/documents/faa-8083-23-seaplanehandbook.pdf>, SHA-256 `e0fd26955d707c6ddb1c9e2fbcc407bb2b8d9ff525a8fbd49324976c39edb6b7`. A work of the United States government | Chapter 4, "Porpoising" (p. 4-9): the nose held too low on the step builds a crest under the bow, each oscillation more severe, and porpoising "can also cause a premature lift-off with an extremely high angle of attack"; chapter 5: it can "throw the seaplane into the air with inadequate airspeed for flight" - what the take-off lesson's nose-low fault is judged by |
| FAA-H-8083-23, *Seaplane, Skiplane, and Float/Ski Equipped Helicopter Operations Handbook*, 2004, part 3 (chapters 4 to 6) | <https://www.faa.gov/sites/faa.gov/files/regulations_policies/handbooks_manuals/aviation/seaplane_handbook/faa-h-8083-23-3.pdf>, SHA-256 `91208b292d3af79136aaf3e632c20a623e8c8033c480492c653a9699ff1e44c4`. A work of the United States government | Chapter 6, "Landing" (p. 6-2): touch down "at the lowest speed possible, in the correct pitch attitude", the attitude "very close to the attitude for taxiing on the step"; "Rough Water Landing" (p. 6-7): "level off just above the water surface", and touch "at a somewhat flatter pitch attitude than usual" - what the S.23's gust hold-off was tried against (docs/status, 2026-10-30) |
| Zarnick, *A Nonlinear Mathematical Model of Motions of a Planing Boat in Regular Waves*, DTNSRDC-78/032, 1978 | Not pinned | The added mass of a planing section, rho (pi/8) b^2, whose rate of change damps heave |

Only the methods and a few numbers are taken; none of the reports' text or
figures is in the repository.

### The Short S.23's published figures

| | |
| --- | --- |
| Source | Flight magazine, as scanned by the Internet Archive (`sim_flight-international_*`): 29 October 1936 (Vol 30 No 1453), "The Aircraft Engineer" supplement p. 440f, the standard boat's specification panel and general arrangement, SHA-256 `332d6bb839f885d5c7032bd690e2393732f92b97b98d8c784921be2ecb2afbfd`; 10 December 1936 (No 1459), p. 619, SHA-256 `f905a346ae576c1150b25043366f37c9cec9d8cfbbe41ae3659b99cefcfb8e6d`; 17 December 1936 (No 1460), pp. 647-649, Arthur Gouge's paper to the Royal Aeronautical Society, part 1, SHA-256 `20268f77f97549b38b59dca42d51e3ecd5d52f2d98bc5a413075e4a347f3a7f5`; 24 December 1936 (No 1461), p. 680, its conclusion and Table II, SHA-256 `611d34fc28e99a53311580a1adb30dd0d09c95280c6af75091e5f3093728578f`; and 9 July 1936 (No 1437), the height over the water line, SHA-256 `76d1b7564cfe5d2553ee6aba92735656e034736edfac980d34df396f446adefe`. Each at `https://archive.org/details/sim_flight-international_<date>_<volume>_<number>` |
| In the repository | `assets/figures/short_s23.xml`: individual numbers, each with its page and column, and the draught scaled from the general arrangement - not the magazine's text, drawings or scans |
| Use | The checks the flight model is held to; see `docs/status/` |

Flight's pages are its publisher's. **Only facts are taken** - numbers, each
cited where it is used, and a few words quoted with each figure to say where
its number is - and a draught measured off its drawing; none of its text,
drawings or scans is in the repository. Nothing suggests Short Brothers,
Flight or its publisher endorses this model.

### The Airbus A380-841: its documents, and the Boeing 747's derivatives

The flight model - `assets/jsbsim/aircraft/a380/a380.xml` - is written for
this project by `tools/make_a380.py`, whose docstring names the source of each
number, and is under its licence, GPL-3.0-or-later. Its engine,
`assets/jsbsim/engine/Trent970.xml`, is JSBSim's `engine/TRENT-900.xml` (at
`v1.3.1`, `3b25f25`) made a Trent 970-84 by the same script, and remains under
JSBSim's LGPL-2.1, whose text ships as `licenses/JSBSim.txt`. A test fails if
the committed files differ from what the script writes. The figures it is held
to are `assets/figures/a380.xml`.

| Document | Copy consulted | What is taken from it |
| --- | --- | --- |
| Airbus, A380 Aircraft Characteristics - Airport and Maintenance Planning, revision 20, 1 December 2025 | <https://www.aircraft.airbus.com/sites/g/files/jlcbta126/files/2025-12/AC_A380_20251201.pdf>, SHA-256 `0973c3655f544f92b9a48ec83cc11f9ece7185b7efecb076919611421c59de09` | Dimensions, the gear's layout, ground clearances, fuel, the payload-range chart (for the operating empty weight), the take-off field length and the final approach speed |
| Airbus, A380 Aircraft Characteristics - Airport and Maintenance Planning, revision of 1 November 2024 | <https://www.aircraft.airbus.com/sites/g/files/jlcbta126/files/2024-11/AC_A380_1124.pdf>, SHA-256 `bc87c23ade075900977b78e4be8965a8762da73fa743dc1f7bd1046b9dd4f3b6` | Figure 3-4-1-991-001-A01 (page 3-4-1 2), Landing Field Length, dry runway: the landing distance, read at 394,000 kg at sea level |
| EASA type certificate data sheet A.110, issue 17, 5 August 2026 | <https://www.easa.europa.eu/en/downloads/7309/en>, SHA-256 `fca8e2e6640e0276eeaeec1c22486bf3a9d31a22ae83d585c06429b1dc9cff3c` | The certification basis, JAR 25 change 15; the weight variants and engines |
| FAA type certificate data sheet A58NM, revision 11, 25 July 2024 | The FAA's Dynamic Regulatory System, SHA-256 `329a98798893eeb41bbe8a3e784996186b7da3a59510083d8e03df0aa21888ea` | The datum, the control surfaces' travel, the maximum operating altitude |
| EASA type certificate data sheet E.012, RB211 Trent 900, issue 12, 16 March 2026 | <https://www.easa.europa.eu/en/downloads/7779/en>, SHA-256 `cc9b0e050db0adf2a4edcfc156b75045a2e947c21ae49169347c8c206974cdb5` | The Trent 970-84's take-off thrust and fan |
| ICAO Aircraft Engine Emissions Databank, version 32, March 2026 | <https://www.easa.europa.eu/en/downloads/131424/en>, SHA-256 `57a9ff572458ad3a3141afc1aea932b5faa5796d279f0ac74600b27869302530` | The Trent 970-84's bypass ratio |
| Airbus, A380 Facts and Figures, February 2022 | <https://www.airbus.com/sites/g/files/jlcbta136/files/2025-01/airbus-a380-facts-and-figures-february-2022.pdf>, read through the Internet Archive, SHA-256 `ec80c978d299ecd2260c3dbdd22652759ae3ae7ef128fd3a4454549ddf0f2a40` | The wing's area and sweep, the cruise Mach, the 575 t variants' zero-fuel weight |
| Airbus, A380-800 specifications page, as archived 17 January 2013 | <http://www.airbus.com/aircraftfamilies/passengeraircraft/a380family/a380-800/specifications/>, read through the Internet Archive | Mmo |
| Airbus, A380-800 Flight Deck and Systems Briefing for Pilots, STL 945.1380/05 issue 3, May 2009 | Only as text at <https://pdfcoffee.com/a380-800-flight-deck-systems-briefing-for-pilots-3-pdf-free.html>, a third party's copy whose integrity cannot be checked; the document says it is for information only | The slats' and flaps' settings for each configuration |
| NASA CR-2144, Heffley and Jewell, Aircraft Handling Qualities Data, December 1972, section IX, the Boeing 747 | <https://ntrs.nasa.gov/api/citations/19730003312/downloads/19730003312.pdf>, SHA-256 `f2976b2d9a3f62471de276c019f314af58b83c92ebd61f915779bea4d784349a`. A work of the United States government | Every stability and control derivative (table IX-2) and the inertias (table IX-3), carried to the A380 |

**Only facts are taken** - numbers, each cited where it is used - not the
documents' text or charts, none of which is in the repository. Airbus's
documents say their curves are "for information only"; this model is not
Airbus's, and nothing suggests Airbus endorses it.

### The Gates Learjet 35A: its flight manual, and NASA's Learjet 23

The flight model - `assets/jsbsim/aircraft/learjet35a/learjet35a.xml` - is
written for this project by `tools/make_learjet35a.py`, whose docstring names
the source of each number, and is under its licence, GPL-3.0-or-later. Its
engine, `assets/jsbsim/engine/TFE731-2.xml`, is JSBSim's `engine/Tay-620.xml`
(at `v1.3.1`, `3b25f25`) made a TFE731-2 by the same script, and remains under
JSBSim's LGPL-2.1, whose text ships as `licenses/JSBSim.txt`. A test fails if
the committed files differ from what the script writes. The figures it is held
to are `assets/figures/learjet35a.xml`.

| Document | Copy consulted | What is taken from it |
| --- | --- | --- |
| Gates Learjet 35A/36A Airplane Flight Manual, FM-108, change 23, FAA approved, with the FC-530 autopilot | A scan at <https://archive.org/details/learjet-35-36-afm-fc-530>, uploaded by a user, SHA-256 `e3e34e6b721854f12c7334b4e8911552eb857360d40bcafade87100919cd3a44` | The limitations, the weight and balance data - stations, chord, gear, fuel - and the performance charts: the stall speeds and take-off field length; and figure 2-2, the horizontal stabilizer's take-off setting by the centre of gravity; and figures 5-52 and 5-53, pages 5-69 and 5-70, the actual and factored landing distances |
| FAA type certificate data sheet A10CE, revision 67, 19 February 2015 | The FAA's regulatory library, read through the Internet Archive, SHA-256 `107c11ef1988b089d5fbf561da9a27938675f5d403d364cb9245733c98ed5114` | The engines' thrust, the controls' travel, the mean aerodynamic chord, the maximum operating altitude |
| NTSB, operational factors group chair's factual report, WPR22FA068 (Learjet 35A N880Z) | <https://data.ntsb.gov/Docket/Document/docBLOB?ID=16325896&FileExtension=pdf&FileName=WPR22FA068+Factual+Report-Final-Rel.pdf>, SHA-256 `b3f302502c0bfba3c81518b0b9ff334d0d8dbf87c2fcd0ee6448694161ea373b` | A 35A's basic empty weight; the span between the tip tanks' centres |
| Learjet 35/35A/36/36A Maintenance Manual (MM-99), chapters 6, 8 and 27 | <https://intaerotechamt.com/Lear/L35AMM/L35AMM-27.pdf>, SHA-256 `a482a9635e2ab6f880bad04cdcf7d4741aadbe827acf627eda90491d2d5e7c75`; <https://intaerotechamt.com/Lear/L35AMM/L35AMM-06.pdf>, SHA-256 `3ae55c96b887dc4e13b01c2683159a8ba637c6fe7f5a93088a07947d85f07f14`; <https://intaerotechamt.com/Lear/L35AMM/L35AMM-08.pdf>, SHA-256 `50e2422ac92fa224e3774eac747468980b593054584872f396df3d4f29f7689d`. A training copy | 27-40-00: the horizontal stabilizer's travel, 1 deg 30' to 1 deg 55' and 8 deg 30' to 9 deg 00' leading edge down from its rigging neutral, measured by clinometer with the aircraft levelled (8-10-00); 6-00-01: the fuselage's outside diameter, 5 ft 3 in; 6-00-02 and 6-00-03: the water lines of the fuselage's bottom, its floor and the engine beams, and the main wheels' station, checked against the model; 6-00-02 figure 1, the Fuselage Structural Station Diagram, and 6-00-03 figure 1, the keel beams: the frames' stations and the keel's heights at which her wheels-up keel contacts stand (frames 1, 9, 15 and 22); 6-00-00 figure 1 sheet 2, the side view: where the ventral fin's lower aft edge is, which her tail strikes the runway with |
| NTSB docket DCA00MA005 (Sunjet Aviation Learjet 35, 1999), Airworthiness 13, attachment 2: Configuration Drawings, Learjet Model 35 - the maintenance manual's chapter 6 as printed in 1999 | <https://data.ntsb.gov/Docket/Document/docBLOB?ID=7412557&FileExtension=pdf&FileName=Airworthiness%2013-Attachment%202-Configuration%20Drawings%20Learjet%20Model%2035-Master.pdf>, SHA-256 `9e49e2213b243627debde4e00a4bbfd323e0e3df693bf19820e8597d55d59080`. A work of the United States government | 6-00-00 figure 1 sheet 2, the front and side views: the heights of the nacelles' centreline (WL 48), the tip tanks (WL 19) and the wing above the fuselage's bottom, and the nacelles' butt line (47.5); with 6-00-01's fuselage diameter, 5 ft 3 in (the intaerotechamt copy above), the fuselage's centreline, WL 31.5 |
| Scholz, Aircraft Design lecture notes, chapter 10, Mass and Center of Gravity, HAW Hamburg | <https://www.fzt.haw-hamburg.de/pers/Scholz/HOOU/AircraftDesign_10_Mass.pdf>, SHA-256 `1f1d00fc44d613a4279fb540880b456890071cc89d7469149b773d85d45121c7` | Table 10.2, Raymer's class I mass groups for transports, by which the Learjet's empty centre of gravity's height, WL 30.5, is estimated from the drawings' heights |
| NASA TN D-6573, Soderman and Aiken, Full-Scale Wind-Tunnel Tests of a Small Unpowered Jet Aircraft with a T-Tail, November 1971 | <https://ntrs.nasa.gov/api/citations/19720002382/downloads/19720002382.pdf>, SHA-256 `683ec716deb22871c4721482a8162b5bb108ee82c9417ad3bea559755fe28025`. A work of the United States government | The Learjet 23's planform, flaps' lift, spoilers' drag, and lateral and directional derivatives; and from figure 7, flaps up at tail incidences of 0.4 and -7 degrees, the stabilizer's pitching moment; its "Tail" section gives the Learjet 23's stabilizer travel, 0.4 to -7.0 degrees, which the 35A's model no longer uses |
| NASA TN D-7647, Parameter Estimation Techniques and Applications in Aircraft Flight Testing, 1974: Wingrove, estimation of longitudinal aerodynamic coefficients | <https://ntrs.nasa.gov/api/citations/19740017456/downloads/19740017456.pdf>, SHA-256 `383dd911fbdd48cf7285634d54ce926bcf93ec086a72456bfb05c93a41cf50fd`. A work of the United States government | A Lear Jet's longitudinal coefficients, identified from flight |
| Ross and Neal (Gates Learjet), Learjet Model 25 Drag Analysis, NASA/Industry/University General Aviation Drag Reduction Workshop, 1975 | <https://ntrs.nasa.gov/api/citations/19760003936/downloads/19760003936.pdf>, SHA-256 `4588391bf60ec5933df769d6ae486036739e3635dae709fba912a2413965f387` | The drag at zero lift and due to lift |
| Miller, Outside Loop Control in Asymmetrical Trimmed Flight Conditions, AFIT thesis, 2004 (DTIC ADA424733), table 1 | <https://archive.org/download/DTIC_ADA424733/DTIC_ADA424733.pdf>, SHA-256 `5d4639e0aeaae92db92cbd0b44623a2c96744680f1f83033a4993874cdcabb43` | A Learjet 25 model's inertias and side force - of low confidence, its table contradicting itself |
| United States Air Force, C-21 fact sheet | <https://www.af.mil/About-Us/Fact-Sheets/Display/Article/104522/c-21/>, read through the Internet Archive | The C-21A's speed at 41,000 ft |

**Only facts are taken** - numbers, each cited where it is used - not the
documents' text or charts, none of which is in the repository. The flight
manual's copy is a user's upload; its numbers agree with the type
certificate's where both give them.

### The Lockheed Martin F-35B and Northrop Grumman B-2A: what is published

The flight models - `assets/jsbsim/aircraft/f35b/f35b.xml` and
`assets/jsbsim/aircraft/b2/b2.xml` - are written for this project by
`tools/make_f35b.py` and `tools/make_b2.py`, whose docstrings name the source
of each number and every estimate, and are under its licence,
GPL-3.0-or-later. Their engines, `assets/jsbsim/engine/F135-PW-600.xml` and
`assets/jsbsim/engine/F118-GE-100.xml`, are JSBSim's `engine/F100-PW-229.xml`
(at `v1.3.1`, `3b25f25`) made each by the same scripts, and remain under
JSBSim's LGPL-2.1, whose text ships as `licenses/JSBSim.txt`. A test fails if
the committed files differ from what the scripts write. Their figures are
`assets/figures/f35b.xml` and `assets/figures/b2.xml`. Much of both aircraft's
performance, and all of their aerodynamics, is not public; what the models
estimate is listed in `docs/PROJECT_STATUS.md`. **The F-35B's lift system -
lift fan, roll posts and swivelling nozzle - is modelled to Rolls-Royce's and
Pratt & Whitney's thrusts** and she hovers and lands vertically; **her short
take-off is flown and measured at 709 ft, longer than the 600 ft required of
her**, and **no transition between jet-borne and wing-borne flight is
flown**, and **no service
ceiling is claimed for it**, because Lockheed Martin publishes none for any
F-35.

| Document | Copy consulted | What is taken from it |
| --- | --- | --- |
| Lockheed Martin, F-35B product card, ©2023, 23-08442_002, PIRA AER2023060207 | <https://www.f35.com/content/dam/lockheed-martin/aero/f35/documents/F-35B%20Product%20Card.pdf>, SHA-256 `cd353921c5351f37b51228fcbc2830a6967760f5084b1a2421f396e2b8571637` | Length 51.2 ft, span 35 ft, wing area 460 sq ft, internal fuel 13,100 lb, the F135-PW-600 at 38,000 lb Max and 26,000 lb Mil, Mach 1.6, range >900 n.mi, 7.0 g |
| Lockheed Martin, F-35 Lightning II Program Status and Fast Facts, April 2020, FG19-24749_004 | <https://www.lockheedmartin.com/content/dam/lockheed-martin/aero/documents/F-35/FG19-24749_004%20F35FastFacts4_2020.pdf>, SHA-256 `fc7ad7c6443ffc357de5d30e61787ee73d002ae29b7acb77986bf00903480a03` | Empty weight 32,300 lb and height 14.3 ft, which the product card does not give; maximum weight "60,000 lb class". It is the newest Fast Facts carrying the specification table: the June 2023, November 2024 and March 2025 editions have dropped it. |
| United States Air Force, B-2 Spirit fact sheet, current as of December 2015 | <https://www.af.mil/About-Us/Fact-Sheets/Display/Article/104482/b-2-spirit/>, read through the Internet Archive, SHA-256 `cabe940c317105cc8d358dcee047675d2150ed9db9f034cb853ebd3f8da22c42` | Its size, weights, engines' thrust, speed, ceiling and range |
| United States Air Force, Abbreviated Accident Investigation Board report, B-2A T/N 89-0129, Whiteman AFB, 14 September 2021, 12 January 2022 | <https://www.afjag.af.mil/Portals/77/AIB-Reports/2021/AAIB%20Report%20-%20B-2%20Mishap%20TN%2089-0129%20-%20FINAL.pdf>, read through the Internet Archive (20220317215755), SHA-256 `8353586f927dcca5dd1f3f6a583f3a5692eba9071940d0b57ded1c4884053376` | The one landing published (pp. 12-13), and not an ordinary one: an emergency landing with two hydraulic systems failed, flown at 143 knots - "slightly higher than the recommended approach speed", for forecast wind shear - at a light weight; touching down at 129 knots, 3.9 degrees of pitch, just under 6 of alpha, its main wheels lifting one side at a time and airborne again for a second, before its left main gear collapsed. Weak evidence of how the aeroplane floats; no number in the model is set from it |
| Sweetman, Inside the Stealth Bomber, 2005, p. 73, and Chudoba, Stability and Control of Conventional and Unconventional Aircraft Configurations, 2001, pp. 201-202 | Not read directly: quoted by Wikipedia's Northrop B-2 Spirit article and by Cross, Faber and Telles, The B2 - Bomber, AOE 4124, Virginia Tech, 2009 (<https://archive.aoe.vt.edu/mason/Mason_f/B2Spr09.pdf>) | That its drag rudders are split (Sweetman) and stand open in flight at low speed (Chudoba). That opened on both sides together they are its speedbrakes is from an enthusiasts' page, targetlock.org.uk's B-2 Spirit: Structure and Systems (<http://targetlock.org.uk/b-2/systems.html>), and Wikipedia's Deceleron article (<https://en.wikipedia.org/wiki/Deceleron>); the two books are quoted by Wikipedia's Northrop B-2 Spirit article (<https://en.wikipedia.org/wiki/Northrop_B-2_Spirit>) and the Virginia Tech project. The drag rudders' size is estimated by eye from published photographs; nothing gives it |
| United States Air Force, AFI 11-2B-2 volume 3, B-2 Operations Procedures, 30 September 2002 | <https://www.bits.de/NRANEU/others/END-Archive/AFI11-2B-2V3.pdf>, SHA-256 `40f95ae53926ed8dfe5ba19d2de48ef1ef9074e07c4e05f3f0fe7a732dad0046` | Nothing: read on 2026-10-13 for a landing distance, it gives none - only that 1,000 ft of overrun is kept beyond the minimum runway required (paragraph 2.4.6) and a go-around where the runway left will not take an aborted take-off (table 3.1). So the B-2A's landing distance is measured from her model (`assets/figures/b2.xml`) |
| NASA CR-2144, Heffley and Jewell, Aircraft Handling Qualities Data, December 1972, section IV, the F-4C | As in the A380's entry above | The F-35B's moments' derivatives and inertias - the F-4C's, the nearest published fighter's |
| Rolls-Royce, "We put the vertical lift in the F-35B Lightning II" (the LiftSystem poster) | <https://www.rolls-royce.com/~/media/Files/R/Rolls-Royce/documents/defence-aerospace/8-1-liftsystem-poster.pdf>, SHA-256 `444cecf30bcabca53016c45c428f184b933ce4281b0055cefe12c318eb7c81ce` | The LiftFan "more than 20,000 lbf"; the roll posts "a further 1,950 lbf of thrust each"; the 3BSM "can rotate through 95 degrees in 2.5 seconds and passes 18,000 lbf of thrust" - the lift system's shares and the nozzle's travel and rate; and the LiftFan "must operate in STOVL conditions which result in a 288 mph crosswind to the LiftFan intake" - 250 kt, the fastest she is let convert at |
| Pratt & Whitney, F135 Engine Fast Facts, Q4 2021, S18016.10.21 | <https://filecache.mediaroom.com/mr5mr_prattwhitney/182932/download/F135%20Fast%20Facts_Q4%202021_Final.pdf>, SHA-256 `5aa0595a9014b5e06d60256f1be604bc2320d2d4d58c8b7ccc2926797353631b` | The F135-PW-600's "Hover Thrust Class 40,650 lbs", the lift system's total in a hover; also its "Short Takeoff Thrust Class 40,740 lbs", which her short take-off is not set to (she makes the hover thrust there too) |
| Lockheed Martin, F-35B product card, ©2015, FG15-1280_002 | <https://www.f35.com/content/dam/lockheed-martin/aero/f35/documents/fg15-1280_002_f-35b_pc.pdf>, SHA-256 `a47cfca78c2bb9587443ff6aa8d8d8b43b55572c4f227c8eef21c1e4dadb19a1` | "40,500 lb Vertical", "Vertical = without afterburner": the hover is flown short of the afterburner |
| Wiegand, Bullick, Catt, Hamstra, Walker and Wurth, F-35 Air Vehicle Technology Overview, Lockheed Martin, AIAA 2018-3368 | <https://www.lockheedmartin.com/content/dam/lockheed-martin/eo/documents/webt/F-35_Air_Vehicle_Technology_Overview.pdf>, SHA-256 `708cfe220fdb55f438c54492beb82fc7c24ed197b1394c1135f7c60f59bd9761` | The fan's inlet guide vanes "provide thrust modulation" (her pitch control in a hover); the roll posts "produce about 10 percent of the vertical thrust" (Rolls-Royce's figures give 9.3); "Thrust split is defined as the ratio of main engine thrust over lift fan thrust, typically used to represent the propulsion system pitching moment applied to the aircraft", and "The 3BSM can vector up to 23,900 pounds of thrust at the maximum rearward thrust split" - her thrust split, her pitch control on the short take-off's run |
| F-35 Joint Program Office (Joe DellaVedova), "F-35B Lightning II Completes First Land-based Ski Jump Launch", DVIDS, 24 June 2015 | <https://www.dvidshub.net/news/167888/f-35b-lightning-ii-completes-first-land-based-ski-jump-launch>, SHA-256 of the page as fetched 2026-10-13 `b84167adced275859862918c51613dd873c1f81f933a2f37d630d2d901d3f75d` | "The F-35B's design allows it to automatically position the control surfaces and nozzles for takeoff": her flaperons drooped in STOVL mode (how far is not published) |
| Walker, Fuller and Wurth, "F-35B Integrated Flight-Propulsion Control Development", AIAA 2013-4243; Walker and Allen, "X-35B STOVL Flight Control Law Design and Flying Qualities", AIAA 2002-6018; Bordignon and Bessolo, "Control Allocation for the X-35B", AIAA 2002-6020 | Behind AIAA's paywall; not obtained, so no hash | Nothing: named as the papers that would give her STOVL control laws, which this model does not rest on |
| Lockheed Martin, "Lockheed Martin F-35B Exceeds STOVL Thrust Requirement", 23 April 2009 | <https://news.lockheedmartin.com/2009-04-23-Lockheed-Martin-F-35B-Exceeds-STOVL-Thrust-Requirement>, SHA-256 of the page as fetched 2026-10-10 `487fbec539c94720db3f5f7bffa306507101d9989060058d566ce21d3c8c0c0f` | "41,100 pounds of vertical thrust against our requirement of 40,550 pounds" in the hover pit: a check on the hover thrust |
| Lockheed Martin, "Lockheed Martin F-35 Joint Strike Fighter Succeeds in First Vertical Landing", 18 March 2010 | <https://news.lockheedmartin.com/2010-03-18-Lockheed-Martin-F-35-Joint-Strike-Fighter-Succeeds-in-First-Vertical-Landing>, SHA-256 of the page as fetched 2026-10-10 `2ade28b0a79c04d89e2ec3f141f149cd473df0124fcd2664929a81b2a2e87f85` | BF-1 "150 feet above the airfield ... hover for approximately one minute then descend": the hover's height and length |
| Lockheed Martin, Code One magazine, "F-35 Lightning II Flight Test Update 1", 18 March 2010 | <https://www.codeonemagazine.com/f35_article.html?item_id=11>, SHA-256 of the page as fetched 2026-10-13 `e5c91d2a99b2e937e5cdfe2c8b3a78f09d9fe290496452add0e84a32f3d320ac` | BF-1's first in-flight STOVL operations (7 January 2010): the lift fan engaged "at 210 knots, then slows to 180 knots with the system engaged before accelerating and converting back to conventional flight mode"; "airborne conversions at 200 knots and 5,000 feet" (23 January); her first hover (17 March): "conversion to STOVL mode at 200 knots. He then slows the aircraft to sixty knots and flies a decelerating approach to a zero airspeed hover at 150 feet above the runway"; her first vertical landing (18 March): conversion "at 200 knots". The speed the transition law converts her at, either way, and its sequence |
| Department of Defense, Selected Acquisition Report (RCS: DD-A&T(Q&A)823-198), F-35, as of December 2014, its performance characteristics | <https://www.esd.whs.mil/Portals/54/Documents/FOID/Reading%20Room/Selected_Acquisition_Reports/15-F-0540_F-35_SAR_Dec_2014.PDF>, read through the Internet Archive (the reading room refuses a download, 403), SHA-256 `bac6ac7d60a7b150456d490ed8023cbc160d4060943a52688df2d4126e3224f8` | The STOVL key performance parameter: "With two 1000# JDAMs and two internal AIM-120s, full expendables, execute a 600 foot ... STO from LHA, LHD, and aircraft carriers (sea level, tropical day, 10 kts operational WOD) and with a combat radius of 450 nm", its current estimate 569 ft; and the vertical landing "with two 1000# JDAMs and two internal AIM-120s, full expendables, and fuel to fly the STOVL Recovery profile" - the short take-off's loading and conditions, and the stores of the vertical landing's |
| Public Domain Aeronautical Software, MIL-STD-210A Atmosphere Models | <https://www.pdas.com/milstd210.html>, SHA-256 of the page as fetched 2026-10-13 `25645e5f485114bf26e38d655fcc9c5d580a60d6aa6263f8fc0bf824f375d73e` | The tropical atmosphere's sea-level temperature, 549.5 R (89.8 F), against the standard's 518.7: the requirement's "tropical day", 17.1 C warmer than standard. MIL-STD-210A itself was not read |
| Raymer, Aircraft Design: A Conceptual Approach, the tipback angle | A textbook | Where the F-35B's main wheels are, which nothing published gives: 15 degrees behind the centre of gravity seen from the ground |

**Only facts are taken** - numbers and a few words quoted with each figure -
not the documents' text. Nothing suggests Lockheed Martin, Northrop Grumman,
Pratt & Whitney, Rolls-Royce, General Electric or the Air Force endorses these models.

### The Mosquito FB Mk VI: its trials, Pilot's Notes and engine curves

The flight model - `assets/jsbsim/aircraft/mosquito-fb6/`,
`assets/jsbsim/engine/merlin25.xml` and
`assets/jsbsim/engine/prop_dh_hydromatic.xml` - is written for this project
and is under its licence, GPL-3.0-or-later; no other simulator's Mosquito is
used. `tools/make_mosquito_fb6.py` writes the airframe and engine, and
`tools/make_mosquito_propeller.py` the propeller. The flight model's numbers
come from these documents, and the figures it is held to
(`assets/figures/mosquito-fb6.xml`) quote them by paragraph or figure.

| Document | Copy consulted | What is taken from it |
| --- | --- | --- |
| A&AEE Boscombe Down report 767,e, 12th part, 1 February 1944: Mosquito FB Mk VI HX809, level speed performance at normal and increased boost rating | Scan at <http://www.wwiiaircraftperformance.org/mosquito/hx809.pdf> and `hx809-level.jpg` beside it, "courtesy Neil Stirling" | Level speeds and full-throttle heights at +18 lb/sq in; the loading; the propellers' type and diameter |
| A&AEE report 767,e, 7th part, 19 September 1943: Mosquito FB Mk VI HJ679, brief performance trials | Scan at <http://www.wwiiaircraftperformance.org/mosquito/hj679.pdf> and `hj679-climb.jpg` | Climb rates, time to 20,000 ft, the boost obtained, the loadings |
| Rolls-Royce, Merlin 24, 25, 26, 27, 224, 225 altitude performance (AVIA 6/5817, fig. 1) | Scan at <http://www.wwiiaircraftperformance.org/mosquito/merlin25-powercurve.jpg> | The engine's power with height at +18 and 3,000 rpm; the reduction gear, 0.42:1 |
| A.P. 2019E, Pilot's Notes for the Mosquito FB 6, 1950 edition | A transcription distributed by Zeno's Warbird Video Drive-In, <http://www.zenoswarbirdvideos.com>; its copy at <https://www.zenoswarbirdvideos.com/Images/Mosquito/MosquitoFB6Manual.pdf> as read again on 2026-10-13 for a landing distance, which it does not give, SHA-256 `6f959cf1ff410096f5764a05107611ab0feddbd414477b154c662c37ce8996fd` | Engine limits, the supercharger's gear change heights, fuel tanks, stalling speeds, safety speeds, single-engine performance, take-off handling |
| A.P. 2019E, Pilot's Notes, 1944 edition | Page scans at <https://www.fs2000.org/2004/02/15/pilots-notes-for-mosquito/> | The swing on take-off; stalling speeds at full load |
| Aircraft Data Sheet, Mosquito B Mk IV, card 3(b), 1 May 1944 | Scan at <http://www.wwiiaircraftperformance.org/mosquito/Mosquito_MkIV_ads.jpg> | Span, wing area, length; the take-off distance over 50 ft |
| Air Fighting Development Unit report 74, tactical trials, Mosquito VI | Scan at <http://www.wwiiaircraftperformance.org/mosquito/Mosquito-VI-tactical.pdf> | Loadings, for the empty weight's estimate |

All are Crown copyright documents of 1943 to 1950. **Only facts are taken** -
numbers, each cited where it is used, and a few words quoted with each figure
to say where its number is - not their text, charts or scans, none of which is
in the repository.

### Aircraft visual models, from FlightGear's aircraft

All sixteen aircraft ship a visual model: fifteen from FlightGear, here, and
the Learjet 35A from Sketchfab, below, because FlightGear has none. The
FlightGear geometry is AC3D
(`.ac`), and for the A380 also 3D Studio (`.3ds`), placed by FlightGear model
XML; `tools/make_models.py` fetches the pinned files listed in
`assets/models/sources.txt`, each by URL and SHA-256, flattens each aircraft's
exterior into one mesh in the body frame and writes
`assets/models/<model>.mesh`. A test fails if what is committed differs from
what the script makes, and another fails if a model ships without the entry
below or an entry names a model that does not ship.

Eight of the fourteen come from a FlightGear directory that states its terms.
The other six state none anywhere in their own directory, and ship on
FGAddon's project-wide requirement that its content is GPL. That is a policy
and not a grant by the author; the project owner decided on 2026-09-20 that
those six ship on it, and each entry below says so and says what was looked
at.

No mesh carries a texture, so a surface takes the flat diffuse colour of its
AC3D material; none carries an animation, so gear and propellers are welded
where the model has them. **The liveries and the control surfaces are this
project's own data**, not FlightGear's: each aircraft's
`assets/models/<id>.livery` is a colour scheme of boxes painted over the
mesh, and its `assets/models/<id>.surfaces` the hinge lines its ailerons,
elevators and rudder turn about, each measured off the mesh's own sections
and saying so; no airline's or air force's markings are copied. Each
model's origin is its FlightGear aircraft's, which is not always its flight
model's, so a model is drawn at its flight model's visual reference point
moved by the offset in `assets/models/alignment.txt`, which
`tools/align_models.py` measures by putting the model's undercarriage on the
flight model's. That file also records what the fit leaves over, because a
flight model and a visual model of the same aeroplane do not always agree,
and each aircraft is held to its own figures.

**The meshes are also measured, not only drawn.** A mesh is the airframe, so
it is where the points an aeroplane comes down on with its wheels up are taken
from: the belly, the nose, the wing tips and the tail. `tools/ground.py`
measures them and writes them into the flight models of the aeroplanes that
had none, and holds each mesh to within 1.5% of its aeroplane's published
length and span, because a height measured off a mesh is only worth what the
mesh's scale is worth. It takes only the height *above the mesh's own tyres*,
a difference within one mesh, so it does not depend on the alignment above -
which for three aircraft is out by between half a metre and two and a half.

**Where the source files are fetched from.** Each of the 75 files in
`assets/models/sources.txt` is pinned by SHA-256 and listed with every URL
known to serve those bytes, tried in order and each checked against the one
pin, so a later URL can only ever give the same file. For the 73 from FGAddon:
first the Subversion server itself at the pinned revision
(`https://svn.code.sf.net/p/flightgear/fgaddon/trunk/Aircraft/...?p=21588`);
then, for the 58 it holds, Software Heritage's archive, which serves a file by
its own SHA-256
(`https://archive.softwareheritage.org/api/1/content/sha256:<pin>/raw/`;
anonymous use allows 120 requests an hour); and last SourceForge's web view of
the same revision, the only URL before 2026-10-01. For the c172p's two files:
the c172p team's GitHub at its pinned commit, then Software Heritage. All 75
were fetched from each listed source other than SourceForge's web view and
matched their pins on 2026-10-01, when that web view was in SourceForge's
"Disaster Recovery mode" and answered every file with a 302 to an 859-byte
HTML page (SHA-256 `f188236c...`).

**Fifteen files are published by this project.** Software Heritage's copy of
FGAddon is from 2022 (its later visits failed), and fifteen files changed
after it; no git repository it archives, nor the aircraft's GitHub
repositories that were checked (Zaretto's F-15, the IDG A320 family, the 787
family, a c182s), holds the same bytes. So they are published, unmodified and
each under the name glideslope caches it by, as assets of this repository's
release `model-sources-r21588`
(<https://github.com/GavinMGlynn/glideslope/releases/tag/model-sources-r21588>,
2026-10-01), with a `SHA256SUMS` and the licence texts their directories carry
(the 787-8's `COPYING`, the A320-family's and the c182s's `LICENSE`, each the
GNU GPL v2). That URL is listed second for each, after the Subversion server
and before SourceForge's web view, so every file has a source outside
SourceForge. They are the 787-8's `787-8.ac` and `787-8.xml`; the A320's six
(`A320-200-CFM.xml`, `A320-common.xml`, `Fuselage/a320.cfm.xml`,
`Fuselage/fuselage.xml`, `Fuselage/res/A320-216.ac`,
`Fuselage/res/CFM56.ac`); the A380's `XML/A380.xml`; the c182's `c182s.xml`;
the F-15's `f15c.ac` and `f15c.xml`; and the Mosquito's `Mosquito-FB6.xml`,
`pdiskL.xml` and `pdiskR.xml`.

### Visual model: c172p - FlightGear's c172p

| | |
| --- | --- |
| Source | The c172p team's own repository, <https://github.com/c172p-team/c172p>: `Models/c172p.xml` and the `Models/c172-common.ac` it places, pitched -3 degrees as that file asks |
| Revision | commit `84477612bba340ab98004a10f8b28a81c18e6169`, 2026-09-02 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `LICENSE`, and GitHub reads the repository as GPL-2.0 |
| In the repository | `assets/models/c172p.mesh`, 45,451 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: c182 - FlightGear's c182s

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/c182s`: `Models/c182s.xml` and the `Models/c182s.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `LICENSE` |
| In the repository | `assets/models/c182.mesh`, 30,169 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: pa28 - FlightGear's PA28-161 Warrior II

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/PA28`: `Models/PA28-161-180.xml`, which is an include of `Models/PA28-161-160.xml`, and the `Models/PA28-161.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `LICENSE` |
| In the repository | `assets/models/pa28.mesh`, 91,464 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: j3cub - FlightGear's J3Cub

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/J3Cub`: `Models/J3Cub.xml` and the `Models/J3Cub.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-3.0: the GNU GPL v3 text verbatim in `copying.txt`, and `readme.txt` says "License: GPL (see file \"COPYING.txt\" for details)" |
| In the repository | `assets/models/j3cub.mesh`, 51,387 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: 737-300 - FlightGear's 737-300

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/737-300`: `Models/737-300.xml` and the `Models/737-300.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-3.0: the GNU GPL v3 text verbatim in `LICENSE.md`, and `README.md` says "This is the 737-300 in Progress and under GNU GPL v3.0" |
| In the repository | `assets/models/737-300.mesh`, 48,318 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: 747-400 - FlightGear's 747-400

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/747-400`: `Models/747-400.xml`, and the `747-400_fuselage.ac`, `747-400_gear.ac`, `747-400_wings.ac` and four placements of `GE_CF6-80C2B1F.ac` it composes |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `COPYING` |
| In the repository | `assets/models/747-400.mesh`, 24,382 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: 787-8 - FlightGear's 787-8

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/787-8`: `Models/787-8.xml` and the `Models/787-8.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `COPYING` |
| In the repository | `assets/models/787-8.mesh`, 28,759 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: a320 - FlightGear's A320-family, the A320-200 with CFM56 engines

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/A320-family`: `Models/A320-200-CFM.xml`, through `A320-common.xml` and `Fuselage/fuselage.xml` to `Fuselage/res/A320-216.ac`, and `Fuselage/a320.cfm.xml` to `Fuselage/res/CFM56.ac` |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL-2.0: the GNU GPL v2 text verbatim in `LICENSE`; the model files carry "Copyright (c) 2026 Josh Davidson (Octal450)" |
| In the repository | `assets/models/a320.mesh`, 107,449 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: a380 - FlightGear's A380

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/A380`: `XML/A380.xml` and the `Models/a380.ac` it places, with the wing (`XML/Wings/wings.xml`), the horizontal tailplane (`XML/htp.xml`), the belly fairing, the four pylons and the four engines, which are 3D Studio rather than AC3D |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no `COPYING`, `LICENSE`, `README` or licence file of any kind at any level of the directory, and `A380-set.xml` names the authors "Ampere.K, I.Cunningham, F.Dalvi, S.Hamilton, et al" and states no terms. |
| In the repository | `assets/models/a380.mesh`, 17,278 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: b2 - FlightGear's B-2 Spirit

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/B-2`: `Models/b2-spirit.xml` and the `Models/spirit.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no licence file at any level, `B-2-set.xml` names the author "Markus Zojer" and states no terms, and `readme-spirit.txt` is a flying guide. |
| In the repository | `assets/models/b2.mesh`, 5,612 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: f35b - FlightGear's F-35B

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/F-35B`: `Models/F-35B.xml` and the `Models/F-35B.ac`, `Models/Engine.ac` and `Models/Gear.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-22 |
| Licence | GPL-3.0, the GNU GPL v3 text verbatim in `License.txt` |
| In the repository | `assets/models/f35b.mesh`, 27,643 triangles, as `tools/make_models.py` makes it; a test fails if it differs. Its `antennas` object is left out: it is a nose air-data boom reaching 1.5 m past the radome, which would make the model 10% longer than the published aeroplane. Without it the mesh is 15.64 m against a published 51.2 ft. |

### Visual model: f15c - FlightGear's F-15C

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/F-15`: `Models/F-15C.xml`, which is an include of `Models/f15c.xml`, and the `Models/f15c.ac` it places. Its missiles, bombs, rails and drop tanks are a payload FlightGear picks, not the airframe, and are left out, as is the boarding ladder |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no licence file at any level, and `README.txt` is a feature list crediting Richard Harrison that states no terms. |
| In the repository | `assets/models/f15c.mesh`, 162,347 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: f22 - FlightGear's F-22 Raptor

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/Lockheed-Martin-FA-22A-Raptor`: `Models/F-22-JSBSIM-Model-File.xml` and the `Models/Lockheed-Martin-FA-22A-Raptor.ac` it places |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no licence file at any level, and `f22-jsbsim-set.xml` names the author "Fabrizio Fracaroli" and states no terms. |
| In the repository | `assets/models/f22.mesh`, 29,949 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: mosquito-fb6 - FlightGear's Mosquito FB Mk VI

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/mosquito`: `Models/Mosquito-FB6.xml` and the `Models/mosquitofb6.ac` it places, with the propeller blades from `Models/pdisk.ac` - the airframe carries hubs and no blades - and without the two discs FlightGear blurs them into |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no licence file at any level, and `mosquito-fbVI-set.xml` names the authors "Ludovic Brenta, Detlef Faber." and states no terms. |
| In the repository | `assets/models/mosquito-fb6.mesh`, 12,506 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### Visual model: short_s23 - FlightGear's Short Empire

| | |
| --- | --- |
| Source | FGAddon, `Aircraft/Short_Empire`: `Models/Short_Empire.xml` and the `Models/Short_Empire.ac` it places, with the four propellers, the four Pegasus Xc engines and their cowling gills, and without the discs the propellers blur into |
| Revision | Subversion r21588 of <https://svn.code.sf.net/p/flightgear/fgaddon/trunk>, 2026-09-19 |
| Licence | GPL, on FGAddon's project-wide requirement that its content is GPL - a policy, not a grant stated by the author, on which the project owner decided on 2026-09-20 that this model ships. What was looked at: no licence file at any level. `Short_Empire-set.xml` and `Models/Short_Empire.xml` each carry "Copyright (C) 2007 - 2025 Anders Gidenstam ... This file is licensed under the GPL license version 2 or later", which is a grant, but it is on those two files and not on the geometry; `AUTHORS` credits the propeller models to the Boeing 314 and the engine model to the Lockheed-Vega, without terms. |
| In the repository | `assets/models/short_s23.mesh`, 85,604 triangles, as `tools/make_models.py` makes it; a test fails if it differs |

### The Learjet's visual model, from Sketchfab

FlightGear has no Learjet of any mark, so the Learjet 35A's model is not
FlightGear's: it is a glTF 2.0 model from Sketchfab, under CC-BY-4.0, which
asks for the credit below wherever the work is shared. It is credited here and
in `README.md`, which ships in every package beside the mesh.

`tools/make_models.py` reads glTF 2.0 with Python's standard library - the
node tree and its transforms, each primitive's positions and indices, and
each material's base colour factor as the flat diffuse colour, turned from
glTF's linear colour to the displayed colour AC3D's materials are written
in. No texture is read, so the parts this model colours by texture - the
fuselage, the nacelles, the fin's paint, the tip tanks - take their factor,
which is white. Normals are not read: they are worked out from the faces by
the same crease angle as every other model's, because the faces are changed
(below) and the model's own normals would no longer fit them.

**How the owner provides it.** Sketchfab gives the download only to a
signed-in account, so no test can fetch it, and at 97 MB it is far too big to
commit. Its line in `assets/models/sources.txt` is `local:` and a path under
`~/.cache/glideslope-models` (or the directory `GLIDESLOPE_MODELS_DIR`
names): sign in at the source URL below, choose Download, "glTF", and put
the archive, unopened, at
`~/.cache/glideslope-models/learjet35a/bombardier_learjet_35a.zip`. The
script checks it against its SHA-256 and refuses any other file.
`tests/cmake/fetch.cmake` passes over a `local:` line, and
`the_committed_learjet_model_is_what_its_script_makes_of_the_owners_copy`
reports itself skipped where the archive is absent - as it is on CI - never
passed.

### Visual model: learjet35a - "Bombardier Learjet 35A" by mudkipz321

| | |
| --- | --- |
| Source | <https://sketchfab.com/3d-models/bombardier-learjet-35a-c0af95a623734d7aba3ca13ce508975f>, by mudkipz321 (<https://sketchfab.com/mudkipz321>): the glTF archive Sketchfab serves, `bombardier_learjet_35a.zip` - `scene.gltf`, `scene.bin`, 29 textures and `license.txt`; its `scene.gltf` names the same title, author, source and licence |
| Revision | The archive the project owner downloaded, 97,449,158 bytes, SHA-256 `1340ab25eeb79dee4afd3fa78310095fdfd1471c128c4b8da105faf3050ce04a`; its files are dated 2023-01-25 and were written by Sketchfab-14.85.0. Sketchfab has no revisions, so the hash is the version |
| Licence | CC-BY-4.0 (<http://creativecommons.org/licenses/by/4.0/>), in the archive's `license.txt`: "Author must be credited. Commercial use is allowed." |
| Credit | This work is based on "Bombardier Learjet 35A" (https://sketchfab.com/3d-models/bombardier-learjet-35a-c0af95a623734d7aba3ca13ce508975f) by mudkipz321 (https://sketchfab.com/mudkipz321) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/) |
| Changed | The exterior alone; the undercarriage lowered; the 888,429 triangles left gathered into 130,084; flat colours, no textures; turned into the body frame. Each is below |
| Left out | The whole cabin and cockpit, by part: the model's parts are named plainly, and only those named as the outside are taken - an allow-list in the script, as `include` is for FlightGear's. 258 parts are left out, 1,782,376 triangles: the seats, belts, buckles, springs and cushions; the panel's dials, switches, buttons, radios, compass and yoke; the throttle and rudder pedals; the tray tables, cup holders and metal box; the cabin's window trims (315,392 triangles on their own), light rings, lights, vents, side walls, door frame and inner shell; the airstair's spring, wires and rope; and the engines' inner stages, shafts and blades behind the fans. The fuselage part carries the cabin floor and trim as its own materials, and those - carpet, fabric and wood, 16,928 triangles, and the cabin door's 256 of fabric lining - are left out of it. Of the model's 2,687,989 triangles, 888,429 are taken. `python3 tools/make_models.py --only learjet35a --list` prints every one |
| Pose | The model's own pose has its main wheels half folded and its nose leg up, as no frame of its animation does. The animation lowers the gear by 11.6 s and begins to open the cabin door at 13.8 s, so the model is taken at 12.5 s: gear down and locked, door shut. The control surfaces are where the animation has them then, the flaps a little down |
| Fewer triangles | Vertex clustering (Rossignac and Borrel, 1993), in the standard library: every vertex in one 4 cm cube and of one colour becomes their mean, and a triangle that collapses goes. No vertex moves more than the cube's diagonal, 7 cm; detail finer than that, such as a centimetre-thick aerial, is lost. 4 cm is the cell that keeps the mesh within the size of the others |
| Size | 15.60 m long, 12.01 m across the tip tanks and 3.84 m high, against the maintenance manual's 48 ft 7 in (14.81 m), 39 ft 6 in (12.03 m) and 12 ft 3 in (3.73 m), 6-00-01 (above): the span within 0.3% and the height 3% over, and the length 5.3% over - the fuselage itself is 14.29 m, and the tailplane's tips trail 1.31 m aft of it. The test that holds every model's size names the Learjet and holds its length to 6%, which the project owner accepted on 2026-10-10: she ships as built, the excess being the artist's tail. Placed on the flight model by `tools/align_models.py`, its wheels are within 0.07 m of the flight model's contacts and its tip tanks and ventral fin within 0.14 m of those contacts, which the flight model takes from the flight manual's stations and the NTSB's drawing |
| In the repository | `assets/models/learjet35a.mesh`, 130,084 triangles, 2.5 MB, as `tools/make_models.py` makes it; a test fails if it differs, where the owner's archive is present |

### The Copernicus DEM, GLO-30 Public

| | |
| --- | --- |
| Source | The Copernicus DEM GLO-30 Public, as Cloud Optimized GeoTIFFs in the AWS Open Data bucket `copernicus-dem-30m` (<https://copernicus-dem-30m.s3.amazonaws.com/readme.html>) |
| Version | The bucket names no release. Its objects are dated 2022-05-09; each tile's metadata gives its creation as 2019-10-19 and its heights as "WGS 84 Geoid EGM08". What is used is pinned file by file, by SHA-256 |
| Pinned | `tests/data/downloads/files.txt`: `Copernicus_DSM_COG_10_S34_00_E151_00_DEM.tif` (33-34 S, 151-152 E), 20,882,213 bytes, SHA-256 `6e20871096986cd00fc3903ea95670a0d83860236a0e4f1360ac9ac67def485d`; and its water body mask, `AUXFILES/Copernicus_DSM_COG_10_S34_00_E151_00_WBM.tif`, 158,882 bytes, SHA-256 `bc3da27a02dfd81e8572bf6bf997eba64b4669403c29269a50e0ad9de326b654` |
| Used | Each tile's heights, and its water body mask - the auxiliary file published beside it, on the same grid - for where the ground is water |
| In the repository | No tile or mask: the tests fetch the tile and its mask into the build tree, or the directory `GLIDESLOPE_DOWNLOADS` names. `assets/dem/coverage.txt` says which 1-degree cells have a tile at 30 m, only at 90 m, or none; `tools/make_dem_coverage.py` makes it from both buckets' `tileList.txt` (30 m: 1,110,900 bytes, SHA-256 `10604e3052c98a09e9216f1a8f0a555a04148419757575f783d4937fd44316dc`; 90 m: 1,111,950 bytes, SHA-256 `e5a5efe088e70506bc1007d22006bdcb09b0ec03177b62f9652363c13f49ed97`), and a test checks it still matches them |
| Licence | "Licence for Copernicus DEM instance COP-DEM-GLO-30-F Global 30m Full, Free & Open", published beside each tile as `INFO/eula_F.pdf` (SHA-256 `32049914c37f14e7d53b48d13d74a49e77c030236e2acc7a0df426f9344feba2`). It grants, free of charge, worldwide and without limit in time, "(a) reproduction; (b) distribution; (c) communication to the General Public; (d) adaptation, modification and combination with other data and information." |

Its Article 6, quoted:

> (a) When communicating to the General Public or distributing the Copernicus
> WorldDEM-30, the User shall inform the General Public of the source by using
> the following notice: © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH
> 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights
> reserved.
>
> (b) Where the Copernicus WorldDEM-30 data have been adapted or modified, the
> User shall provide the following notice: "produced using Copernicus
> WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH
> 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights
> reserved".
>
> (c) Users exercising the right of distribution or communication to the General
> Public of the Copernicus WorldDEM-30, modified or not, must ensure that the
> Subsequent Users understand that neither the Licensor nor any other legal
> entities in charge of the Copernicus programme or the delivery of Copernicus
> data and information under the Copernicus programme may be held liable with
> regard to any aspect of the Copernicus WorldDEM-30. The following sentence or
> its translation in any language shall be added by such Users in a licence or
> any legal warning or notice covering their distribution or communication to
> the General Public of the Copernicus WorldDEM-30: "The organisations in charge
> of the Copernicus programme by law or by delegation do not incur any liability
> for any use of the Copernicus WorldDEM-30".
>
> (d) User shall make sure not to convey the impression to the General Public
> that the user's activities are officially endorsed by the Provider, the
> Licensor or any other legal entities in charge of the Copernicus programme or
> the delivery of Copernicus data and information under the Copernicus
> programme.

**Its stated accuracy**, from the Copernicus DEM Product Handbook (version 5.0,
29 November 2022, <https://dataspace.copernicus.eu/sites/default/files/media/files/2024-06/geo1988-copernicusdem-spe-002_producthandbook_i5.0.pdf>,
SHA-256 `b5a0b027bddef7122e39de368dba9cf10adce8631a2e3026d246b4be98c3f0c4`),
for the EEA-10, GLO-30 and GLO-90 instances, quoted:

> Absolute Vertical Accuracy 1) 2) 3) < 4m (90% linear error)
>
> 3) Due to the global coverage of the TanDEM-X DEM / WorldDEM / Copernicus DEM,
> all accuracy statistics and values stated in this document are calculated as
> an arithmetic mean. Local deviations can occur.

**Its water body mask**, from the same handbook (section 1.2.5.4 and its
table 8, page 21), quoted:

> The Water Body Mask (WBM) shows all DEM pixels, which are classified as water
> and edited according to the categories Ocean, Lake or River. Table 8 shows the
> meaning of the pixel values.

Its values are 0, no water; 1, ocean; 2, lake; 3, river (`world::Water`).
Its format (section 1.2.5, "8 Bit unsigned integer, GeoTIFF") is read by
`world/geotiff.hpp` as the heights are; a test holds it to an independent
decoder's reading of the pinned mask. The mask is not shown: it says only
where the ground is water, and so where a landplane ditches.

**What that asks of glideslope, and where it is done.** The client draws
terrain made from the DEM - adapted, so notice (b) - and `glideslope_cli height`
prints heights from it. Both show notice (b) wherever the data are shown: the
client along the bottom of every frame that has terrain in it, as its other
credits are, and the CLI after the heights (`world::copernicus_dem_notice`).
The client's font has capitals, digits and a little punctuation and no
copyright sign, so on screen the notice is in capitals with "(C)" for "©"; a
test reads it back out of the frame. (c)'s sentence is in `README.md`, which
every package carries, with the notice. Nothing says or suggests the Copernicus
programme endorses this project, as (d) asks.

### Every runway in the world, OurAirports' `runways.csv`

| | |
| --- | --- |
| Source | OurAirports' data, <https://github.com/davidmegginson/ourairports-data>, the file `runways.csv` |
| What it is | Every runway OurAirports knows of, one line a runway: its airport, length and surface, whether it is closed, and each end's ident, position, elevation and true heading. 48,267 runways; 27,116 ends with a place and a heading, open and not a helipad |
| Pinned | The repository's commit `a46b8eb13173dc6351a7b6abaf34bd0ec9db48d0` (2026-09-25); `tests/data/downloads/files.txt`: `ourairports-runways.csv`, 3,965,993 bytes, SHA-256 `ae9a7661f230731cb4fef3a291991cd440f8a68593f41d773092798fc6ec9a8c` |
| In the repository | `assets/runways/strips.csv`, made from it; the file itself is fetched, as the DEM is |
| Use | Where a plan that takes off takes off from (`world/runways.hpp`): a language model names a runway, and where it is comes from here. And, reduced by `tools/make_runway_strips.py` to `assets/runways/strips.csv` (about 0.93 MB: every open runway, not a helipad or on water, whose ends the file places - its ends, their elevations and its width), the collision ground under every runway (`world/runway_ground.hpp`, decided 2026-10-01), on the server and in every client's prediction alike. A test holds the committed strips to what the script makes of the pinned file |
| Licence | **Public domain.** The repository's `LICENSE` is the Unlicense: "This is free and unencumbered software released into the public domain." |

### The EGM2008 geoid, GeographicLib's 5-minute grid

| | |
| --- | --- |
| Source | GeographicLib's geoid distribution, `egm2008-5.zip` from <https://sourceforge.net/projects/geographiclib/files/geoids-distrib/>, listed on <https://geographiclib.sourceforge.io/C++/doc/geoid.html> |
| Fetched from | Two sources, tried in order, each checked against the one pin: first deck.gl's data repository on GitHub at commit `f0b91db87bec5db75736e62cc4ab94c88072ea55` (<https://raw.githubusercontent.com/visgl/deck.gl-data/f0b91db87bec5db75736e62cc4ab94c88072ea55/egm/egm2008-5.zip>, committed 2020-12-21 as "earth gravity model"), which holds GeographicLib's zip byte for byte - the same 16,773,259 bytes and SHA-256, checked 2026-10-01; then SourceForge's own download link. On 2026-10-01 SourceForge was in "Disaster Recovery mode" and its link served an 859-byte HTML page (SHA-256 `f188236c...`) and its mirrors redirected back to a host answering 522, which reddened the tree on every platform; the pin was kept, as the file is the same |
| What it is | NGA's Earth Gravitational Model 2008 evaluated on a 5-arc-minute grid, 4320 by 2161 points, quantised to 3 mm; its header says "WGS84 EGM2008, 5-minute grid", dated 2009-08-29, with a maximum bilinear interpolation error of 0.478 m (RMS 0.012 m) |
| Pinned | `tests/data/downloads/files.txt`: `egm2008-5.zip`, 16,773,259 bytes, SHA-256 `408f05e0c04a9f2e17b9ea2d27123f936e9dea60128bb3411a272f8ddbe318dd` |
| In the repository | Nothing: fetched, as the DEM is |
| Use | Converting the DEM's heights above the geoid to heights above the WGS84 ellipsoid (`world/geoid.hpp`) |
| Licence | **Public domain**, as the model's. GeographicLib's geoid page and the zip state no terms of their own for the grids (of the library, GeographicLib's documentation says: "It is licensed under the MIT License; see LICENSE.txt."). The grid is NGA's EGM2008 evaluated by GeographicLib, and PROJ's data package, which redistributes NGA's EGM2008 as a grid GeographicLib produced, records it so; see below |

PROJ-data's `us_nga/us_nga_README.txt`
(<https://github.com/OSGeo/PROJ-data/blob/master/us_nga/us_nga_README.txt>),
quoted:

> ### Vertical grid: EGM2008 geoid model
>
> *Source*: [NGA](http://earth-info.nga.mil/GandG/wgs84/gravitymod/egm2008/egm08_wgs84.html)
> *Format*: GeoTIFF converted from GTX
> *License*: Public Domain
>
> 2.5 minute worldwide geoid undulation grid that transforms physical heights
> to WGS84 ellipsoidal heights.
>
> This file has been produced by [GeographicLib](https://geographiclib.sourceforge.io/html/gravity.html)
> using the EGM2008 gravity model

NGA's own page could not be read when this was recorded; the statement above
is PROJ's, about the same model.

### Surveyed heights the DEM is tested against

| | |
| --- | --- |
| In the repository | `tests/data/dem/surveyed.txt`: twelve runway ends, five coastal waters and five summits, each with its position, height and source |
| Runway ends | The FAA's airport data - surveyed runway-end positions and NAVD 88 elevations - as published by AirNav (`https://www.airnav.com/airport/<ID>`), read 2026-09-18, for KDEN, KLAS, KBOS, PAJN, PANC and PABR. Individual numbers, not AirNav's pages |
| Summits | The US National Geodetic Survey's datasheets for triangulation stations GT1811, KL0637, FQ0624, GM0779 and CD0994 (`https://geodesy.noaa.gov/api/nde/pid?pid=<PID>`), read 2026-09-18: adjusted NAD 83 positions and NAVD 88 heights. Works of the United States government |
| Coastal waters | Positions chosen off coasts, whose height is sea level by definition |

### Imagery: EOX's Sentinel-2 cloudless, 2016

| | |
| --- | --- |
| Source | EOX IT Services GmbH's Web Map Tile Service, `https://tiles.maps.eox.at/wmts/1.0.0/`, layer `s2cloudless` ("Sentinel-2 cloudless layer for 2016 by EOX - 4326"), tile matrix set `WGS84` - latitude and longitude, two tiles across at level 0 - JPEG tiles of 256 pixels, read to level 13, about 10 m a pixel (`gfx::open_imagery()`) |
| What it is | A cloud-free mosaic of the whole Earth made from the Copernicus Sentinel-2 satellites' images of 2016 |
| Version | The 2016 layer, which EOX no longer changes: its tiles are dated 2 August 2017 (`Last-Modified`) |
| In the repository | Nothing. The client fetches tiles as the view needs them and keeps them in `cesium-cache.sqlite` in the cache directory for as long as the service's `Cache-Control: max-age=604800`, a week, allows; the terrain test's reference keeps the tiles it reads in the downloads directory |
| Licence | **CC BY 4.0.** The service's own capabilities document (`WMTSCapabilities.xml`, read 2026-09-18) says of the layer: "EOxCloudless https://cloudless.eox.at by EOX IT Services GmbH (Contains modified Copernicus Sentinel data 2016) released under Creative Commons Attribution 4.0 International License." EOX's announcement (<https://eox.at/2017/08/sentinel-2-global-cloudless-mosaic/>) says the same, and that the service endpoints may be used directly in an application. The later years' layers are CC BY-NC-SA 4.0 and are not used |
| Credit | **"Sentinel-2 cloudless - https://s2maps.eu by EOX IT Services GmbH (Contains modified Copernicus Sentinel data 2016)"**, the text EOX asks for, on every frame with imagery in it, in capitals as the client's font has them. Changes made: the tiles are resampled onto the terrain and lit by its slope |

EOX's announcement, quoted:

> Sentinel-2 cloudless by EOX IT Services GmbH is now licensed under a
> Creative Commons Attribution 4.0 International License.

The Copernicus Sentinel data the mosaic is made from are named in the credit,
as EOX's text has them.

### Buildings: Overture Maps Foundation's buildings theme

| | |
| --- | --- |
| Source | Overture Maps Foundation's tiles of its buildings theme, one PMTiles archive (version 3) of Mapbox Vector Tiles, zoom 0 to 14, on AWS's open data bucket: `https://overturemaps-extras-us-west-2.s3.amazonaws.com/tiles/<RELEASE>/buildings.pmtiles` (<https://docs.overturemaps.org/examples/overture-tiles/>). Its layers `building` and `building_part` are read, at zoom 14, for each footprint's outline, `height`, `num_floors`, `min_height`, `min_floor`, `has_parts` and `is_underground` (`world/buildings.hpp`) |
| What it is | OpenStreetMap's buildings, with the footprints Microsoft's Global ML Building Footprints, Google's Open Buildings, Esri's Community Maps and the others named below found where OpenStreetMap has none, merged by Overture: 181 GB for the whole world (release 2026-12-16.0, 16,058,666 tiles) |
| Version | **The newest release the bucket lists**, asked at most once a day (`world::BuildingArchive`). Overture publishes a release a month and keeps the two newest releases' tiles, taking older ones away, so a pinned release would stop working within two months: the release is chosen at run time, named in the cache, and each range of it is read against the ETag its first range came with (`If-Match`). Read 2027-01-01: releases 2026-11-18.0 and 2026-12-16.0 listed |
| In the repository | Nothing. The client fetches the ranges its tiles need into `buildings/<RELEASE>/` in the cache directory, and reads them from there after; the tests build their own archives |
| Licence | **ODbL 1.0** for the theme, Overture's attribution page (<https://docs.overturemaps.org/attribution/>, read 2027-01-01): "Buildings - License for theme: ODbL". The sources it names under it: © OpenStreetMap contributors, under the Open Database License; Esri Community Maps contributors, under CC BY 4.0; Global ML Building Footprints, licensed by Microsoft under the Open Database License; Google Open Buildings, under CC BY 4.0; the USGS 3D Elevation Program; Qian Shi et al., "A First High-quality Vector Data of Buildings in East Asian Countries Based on a Comprehensive Large-scale Mapping Framework", Zenodo, 22 July 2023, doi:10.5281/zenodo.8174931, under CC BY 4.0; work derived from BTN 2024, ign.es, under CC BY 4.0; and information licensed under the Open Government Licence - Vancouver, from the City of Vancouver. What is drawn is a Produced Work under the ODbL: no database is conveyed, and nothing of it is in the repository |
| Credit | **"Buildings (c) OpenStreetMap contributors, Overture Maps Foundation"**, on every frame with buildings in it (`world::buildings_credit`), in capitals as the client's font has them: the line Overture's own Explore tool shows "to adhere to the requirements of the Open Database License" for data made wholly or in part from OpenStreetMap's. The other sources are credited here, in full. Changes made: footprints are cut to their tiles' edges, raised to flat-roofed blocks from the ground the DEM gives, and lit by the sun |

Overture's attribution page, quoted:

> Some of the data sources we use in Overture datasets require their own
> attribution, according to their licenses. For example, our Explore tool
> displays several datasets that are made wholly or in part from
> OpenStreetMap data, so we added the following line of attribution to adhere
> to the requirements of the Open Database License: © OpenStreetMap
> contributors, Overture Maps Foundation.

**Why not OpenFreeMap's tiles**, the other source of OpenStreetMap's buildings
with no key: its terms (<https://openfreemap.org/tos/>, "Last Updated: December
19, 2026") forbid users to "Collect data from the service in automated ways,
except for offline downloads as described below", and those are a user's own
downloads of at most 3,000 tiles. A flight's fetching of the tiles it passes
over is not clearly either. Overture's archive is on a bucket made to be read
in ranges by anybody, as the DEM's is.

### METARs from aviationweather.gov

| | |
| --- | --- |
| Source | The Aviation Weather Center's Data API, of the US National Weather Service (NOAA): `https://aviationweather.gov/api/data/metar?ids=<ICAO>&format=json`, documented at <https://aviationweather.gov/data/api/> |
| Version | None: a METAR is the latest observation. What the program reads is each report's raw text (`rawOb`), with the station's position and elevation |
| In the repository | `tests/data/weather/aviationweather-metars-2026-09-17T1600Z.json`: one response, fetched 2026-09-17 at about 16:08 UTC, for CYYZ, EGLL, KBOS, KDEN, NZCH, PABR, SCCI, UUEE, YSSY and ZBAA, unmodified. `tests/data/weather/aviationweather-gusts-2026-09-18T0800Z.json`: the three reports with gusts - EGPH, KABQ and KMWN - of one response for 69 stations fetched 2026-09-18 at about 08:25 UTC, each report as the response gave it. `tests/data/weather/aviationweather-shear-2026-09-18.json`: five reports found searching 2026-09-18's responses for wind shear and its remarks - LPPT's `WS R02` and RJAA's `WS R34R`, from a week's history of 49 stations, and KJAC's `WSHFT`, KCQC's and KABQ's `PK WND`, from 1,357 reports over eight regions - each as the response gave it. `tests/data/weather/aviationweather-runway-states-2026-10-13.json`: one response for ULLI, USSS, UUEE and UUWW, fetched 2026-10-13 at about 15:08 UTC (the 15:00 reports), unmodified, SHA-256 `3244e97d6751854ba62c6f2c0420aaeb8dd98badb0fdc87dbeae6a8c3e66d4a4`: six runway-state groups, found by asking for six hours of 30 stations across Russia, Central Asia, the Caucasus, the Nordic and Baltic States and Central Europe - the ten Russian stations among them sent the group in every report, and none of the other twenty in any |
| Use | `world/weather.hpp`: the surface wind, temperature and QNH a flight's weather starts from; `glideslope_cli weather STATION`; `glideslope --weather STATION` |
| Licence | **Public domain**, as National Weather Service information. The API page's "Disclaimer" link is <https://www.weather.gov/disclaimer>; see below |
| Credit | Not required. `glideslope_cli weather` names the source; nothing presents the data as official NWS material |

The National Weather Service's disclaimer, read 2026-09-17, quoted:

> The information on National Weather Service (NWS) Web pages are in the public
> domain, unless specifically noted otherwise, and may be used without charge
> for any lawful purpose so long as you do not: 1) claim it is your own (e.g.,
> by claiming copyright for NWS information -- see below), 2) use it in a
> manner that implies an endorsement or affiliation with NOAA/NWS, or 3) modify
> its content and then present it as official government material.

The Data API page's own guidelines, quoted, which the program keeps to - it
sends its own User-Agent, and asks for one station when a flight starts and
every fifteen minutes after:

> Set a custom user agent to prevent automated filtering inadvertently blocking
> valid traffic. Consider product update frequency. For example most METARs
> update once per hour and TCF is issued every other hour. Wait between
> consecutive requests — maximum 100 requests per minute. Exceeding request
> limits will result in access being blocked.

### Winds aloft from Open-Meteo

| | |
| --- | --- |
| Source | Open-Meteo's free forecast API, `https://api.open-meteo.com/v1/forecast`, asking for wind speed, wind direction, temperature and geopotential height on 19 pressure levels from 1000 to 30 hPa, and wind speed and direction 10, 80, 120 and 180 m above the ground, hourly, for one day (`world::open_meteo_url`) |
| Version | None: the forecast for the hour asked for. Open-Meteo combines national weather services' models, chosen per place |
| In the repository | `tests/data/weather/open-meteo-sydney-2026-09-17.json`: one response for -33.9461, 151.1772 (the grid point -33.919155, 151.1596), 2026-09-17 00:00 to 23:00 UTC, fetched 2026-09-17, unmodified. `tests/data/weather/open-meteo-sydney-2026-09-18.json`: the same request with the winds 10, 80, 120 and 180 m above the ground added, 2026-09-18 00:00 to 23:00 UTC, fetched 2026-09-18, unmodified |
| Use | `world/winds_aloft.hpp`: the wind and temperature above the surface; `glideslope_cli weather STATION`; `glideslope --weather STATION` |
| Licence | **CC BY 4.0**, with Open-Meteo's terms for the free API: non-commercial use only, and under 10,000 calls a day. This project is free software with no subscriptions or advertising; a server run for profit would need Open-Meteo's commercial API |
| Credit | **"Weather data by Open-Meteo.com"**, with a link to <https://open-meteo.com/>. `glideslope_cli weather` prints it with the link and the licence; the client's HUD shows it along the bottom whenever the flight is in reported weather (`world::open_meteo_credit`); this entry credits the recorded response. Changes made: the levels' geopotential heights are converted to geometric heights, and winds from speed and direction to north and east components |

Open-Meteo's terms (<https://open-meteo.com/en/terms>), read 2026-09-17, quoted:

> By using the Free API for non-commercial use you agree to following terms:
> Less than 10'000 API calls per day, 5'000 per hour and 600 per minute. You
> may only use the free API services for non-commercial purposes. You accept to
> the CC-BY 4.0 licence, as specified in the licence conditions.

Its licence page (<https://open-meteo.com/en/licence>), quoted:

> API data are offered under Attribution 4.0 International (CC BY 4.0) [...]
> Attribution: You must give appropriate credit, provide a link to the licence,
> and indicate if changes were made. You may do so in any reasonable manner,
> but not in any way that suggests the licensor endorses you or your use. You
> must include a link next to any location Open-Meteo data are displayed, for
> example: `<a href="https://open-meteo.com/">Weather data by Open-Meteo.com</a>`

A HUD cannot hold a link; the client shows the credit's text on screen and
prints it with the link when the flight's weather is fetched, as
`glideslope_cli weather` does.

### The runway's condition: what a wet or slippery runway gives a braked wheel

Read by `sim/runway_condition.hpp` and `world/weather.hpp` (2026-10-10).

| | |
|---|---|
| Source, the codes and their coefficients | FAA Advisory Circular 25-32, *Landing Performance Data for Time-of-Arrival Landing Performance Assessments*, dated 12/22/15: table 2, Runway Surface Condition - Pilot-Reported Braking Action - Wheel Braking Coefficient Correlation Matrix, and section 8.3. As published at <https://www.faa.gov/documentlibrary/media/advisory_circular/ac_25-32.pdf>, SHA-256 `e9588da75cd51d8f9d3c005eb4d289166b380da3412de366ec8cd553484e82f4` |
| Source, the wet runway's coefficient | 14 CFR 25.109(c)(1)-(2), the smooth wet runway's maximum tire-to-ground braking coefficient - its four curves, for 50, 100, 200 and 300 psi, "maximum airplane operating tire pressure", linearly interpolated between - and the anti-skid efficiencies (0.80 fully modulating, 0.50 quasi-modulating, 0.30 on-off), as on eCFR (<https://www.ecfr.gov/current/title-14/part-25/section-25.109>), read 2026-10-10 and 2026-10-13; its curves are the image <https://img.federalregister.gov/ER18FE98.004/ER18FE98.004_large.png>, SHA-256 `6c2acab7c86f16054363fe7d2c7fe0b5173335bb6f0a9eb26549e4ed42451d38`, and the same section as printed in the 2024 CFR, <https://www.govinfo.gov/content/pkg/CFR-2024-title14-vol1/pdf/CFR-2024-title14-vol1-sec25-109.pdf>, SHA-256 `a310bd56b4ad2190a3f77235b296dd33f12e43d81ec9b093b2c259b8421daef9`. AC 25-32 table 2's note 3 (above) scales its other codes by 0.625 and 0.375 for the lesser anti-skids, and its note 4 gives the hydroplaning speed 9 sqrt(P) for the tyre's own P |
| Source, a wet tyre's grip sideways | NASA TN D-7743, Dreher and Tanner, *Experimental Investigation of the Braking and Cornering Characteristics of 30 x 11.5-14.5, Type VIII, Aircraft Tires with Different Tread Patterns* (1974), table II: maximum braking and unbraked cornering coefficients on damp concrete, five tyres, 0 to 12 degrees of yaw, 5 to 100 kt; the share of cornering over braking 0.571, 0.603 and 0.769 at 5, 50 and 100 kt. <https://ntrs.nasa.gov/api/citations/19740026374/downloads/19740026374.pdf>, SHA-256 `aef17430edc465e3f947d3c5db8023aed4ff56a570da85a7f13bb657f64f4f85`. Checked against, and the dry cornering from, NASA TN D-7351, Tanner and Dreher, *Cornering Characteristics of a 40 x 14-16 Type VII Aircraft Tire and a Comparison with Characteristics of a C40 x 14-21 Cantilever Aircraft Tire* (1973), figure 7, read 2026-10-14: <https://ntrs.nasa.gov/api/citations/19730023216/downloads/19730023216.pdf>, SHA-256 `191cf7bbdc3035b166286f83255b9700b1084b9a6df1f97f74a95241b0d8da0c`. Both measured wet (damp and flooded) concrete only: the side grip on snow, slush and ice (codes 1 to 4) carries the wet share to their own coefficients, an extrapolation no source here measured |
| Source, a wheel braked without anti-skid | NASA TM X-72650, Horne, *Wet Runways* (1975), figure 8: mu skid against mu max on a wet runway, about 0.6 of it at 5 to 20 kt and 0.5 from 60 kt; 0.55 taken. <https://ntrs.nasa.gov/api/citations/19750012279/downloads/19750012279.pdf>, SHA-256 `0f8ead061dad89b0ccc76a57e4c575aaf4299098cfd09cba65c784017786c6c1`. Agreeing, NASA TP-1080 (Yager and McCarty, 1977) table I, mu skid near mu max below 10 kt and 0.5 to 0.8 of it from 30 to 75 kt: <https://ntrs.nasa.gov/api/citations/19780005100/downloads/19780005100.pdf>, SHA-256 `640a711b528697eeb6e6c3d79f507ccfbf874c2d03f7303d0f262dc486800a7d` |
| Source, the wet runway's length | 14 CFR 121.195(d): 115 per cent of the dry runway, as on eCFR (<https://www.ecfr.gov/current/title-14/part-121/section-121.195>), read 2026-10-10 |
| Source, how far a METAR's weather reaches | ICAO Annex 3, appendix 3, on present weather (VC: between about 8 and 16 km of the aerodrome; paragraph not checked) and the Federal Meteorological Handbook No. 1 (vicinity: 5 to 10 statute miles); not downloaded, named |
| Source, a METAR's runway-state group and recent weather (2026-10-14) | WMO-No. 306, *Manual on Codes*, Volume I.1, Part A, 2011 edition updated in 2013: FM 15 regulation 15.13.6 (RDRDR/ERCReReRBRBR, SNOCLO, CLRD//, and the note on designators 88, all runways, and 99, the last report repeated), regulation 15.13.2 (recent weather, REw'w'), and code tables 0919 (deposits), 0519 (extent), 1079 (depth) and 0366 (friction or braking action). As copied at <https://www.eoas.ubc.ca/courses/atsc303/Instruments/wmo_guides/wmo_306-vI1_en-2013.pdf>, SHA-256 `2ed7574aa9014eb702e477317f70adad43cd2152582942579524d482ee736eb9`; WMO's own library (<https://library.wmo.int/idurl/4/35713>, the 2019 edition) answers a script with a challenge page, so the 2013 copy is the one read. The older eight figures, RRRRERCReReRBRBR with the designator by regional air navigation plan: the 1995 edition's regulation 15.13.6, as copied at <https://maths.ucd.ie/met/msc/fezzik/Met-Labs/WMO306vol-I-1PartA.pdf>, SHA-256 `ba60b39a6f9f9ca77e6f71eb5f11a674d47f9e50936d3c32f695e411f2a393e3`; that plan's convention of 50 added to a right parallel's number (the European ANP FASID, not itself found) as decoding guides give it, e.g. <https://nl.ivao.aero/training/meteo/runwaystate>, read 2026-10-14 |
| Source, the group's end in ICAO's METAR (the GRF, 2021) | ICAO State letter AN 10/1.1 ... AN 2/33-20/73, 30 July 2020, adopting Amendment 80 to Annex 3 among the GRF's amendments: recommendation 4.8.1.5 includes the state of the runway in METAR and SPECI only until 3 November 2021, and table A3-5 its ranges (runway 01-36, 88, 99; extent 1, 2, 5, 9; depth 00-90, 92-99; friction 00-95, 99). As published at <https://www.icao.int/sites/default/files/SAM/Documents/073e.pdf>, SHA-256 `00be218b222aef9774657a5324237912099aa6874cb1721b2e5e8c1f604cb63f`. Some States still append the group (Russia's METARs, for one), so it is read where it is sent |
| Source, how long a runway stays wet | None found: half an hour is this project's estimate (`world::still_wet_after_rain_s`); no study of runways' drying was found, and general guidance on pavement - half an hour to an hour and a half in sun, hours overcast - is not a source to cite |

### Each landplane's main tyres and brakes

Read by `sim/catalogue.hpp` from each `assets/aircraft/*.aircraft` file's
`brakes` line (2026-10-13): the main tyres' pressure, which 25.109(c)(1)'s
curves are read at, and the brakes' anti-skid. **Four pressures are
estimates** (F-22A, F-35B, B-2A, Mosquito), and **no document names the
class of anti-skid** of the 737-300's Hydro-Aire Mark III nor of the four
military aircraft' systems: fully modulating is this project's reading.

| Aircraft | psi | Anti-skid | Source |
|---|---|---|---|
| 737-300 | 201 | fully modulating (reading) | Boeing D6-58325-6 rev E (Nov 2023), 7.2.4, loaded, at 140,000 lb: <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/737CL_REV_E.pdf>, SHA-256 `abe0baae09d582ecd63c5dd048117fd1ef3812b702c2e3096e0af10c4c8af360`. Its anti-skid the Hydro-Aire Hytrol Mark III: Hydro-Aire's publications index, <https://www.craneae.com/sites/default/files/documents/Hydro-Aire_Pubs_Index.pdf>, SHA-256 `16791f86f063e05024d671e21103734bd624bdbed0c2312bc3bcfbea99a81214`; its efficiency within 5 per cent of a digital system's, the FAA Aircraft Braking Performance Technical Working Group's white paper (2019), <https://www.faa.gov/sites/faa.gov/files/2022-05/508.2019_07_18_ABTWG_WhitePaperFINAL-FAA_HE_PG_7-22-2019.pdf>, SHA-256 `91ef48911825b77c038652fe808581bba7c3ee41af1672a4ba2649682177ae96` |
| 747-400 | 200 | fully modulating | Boeing D6-58326-1 rev F (Dec 2024), 7.2, loaded, at 873,000-877,000 lb: <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/747-400_Rev_F.pdf>, SHA-256 `9dd5baf00f3b9e5fdaa0bdf25425e1e65c9c6ee440d5b5c547956f95ccacef08`; Hydro-Aire's brake system control unit (the index above) |
| 787-8 | 228 | fully modulating | Boeing D6-58333 rev Q (Oct 2025), 7.2, loaded, at 503,500 lb: <https://www.boeing.com/content/dam/boeing/v2/airports/acaps/787_ACAP_Rev_Q.pdf>, SHA-256 `b9f0398de13da78aa0391b9aefa32b1ecdecf5032d83413381018aeae81c57f6`; Hydro-Aire's digital brake system control (the index above) |
| A320 | 209 | fully modulating | Airbus A320 Aircraft Characteristics, Airport and Maintenance Planning (Jul 2026), 7-2-0, 46x17R20 at 77,400 kg: <https://mediaassets.airbus.com/pm_38_916_916266-iujedqawwy.pdf?fileName=aca32001-jul-2026-2.pdf>, SHA-256 `38ea27dbe76b510fb4fc83ae991f81732c5c28b2a29266f145a8356133876831`; the BSCU's anti-skid holding each wheel's slip, AAIB report 6/2007, 1.6.2.2: <https://assets.publishing.service.gov.uk/media/5422f8afe5274a1317000735/6-2007_JY-JAR.pdf>, SHA-256 `46415b297ae18e374e7220d9e1b2f4220ab9a1e8b7a1f64b6abf2534a81c5231` |
| A380 | 218 | fully modulating | Airbus A380 Aircraft Characteristics (Dec 2025), 7-2-0, 15 bar at 562,000 kg: <https://www.aircraft.airbus.com/sites/g/files/jlcbta126/files/2025-12/AC_A380_20251201.pdf>, SHA-256 `0973c3655f544f92b9a48ec83cc11f9ece7185b7efecb076919611421c59de09` |
| C172P | 28 | none | Cessna 172P Pilot's Operating Handbook, 30 May 1980, 8-14: <https://michiganflyers.squarespace.com/s/C-172P-POH-N53703.pdf>, SHA-256 `38e7e772cf8400b54a3ea6f8d1faf5aaac5349e9873bfb8644131c4af173641b` |
| C182S | 42 | none | Cessna 182S Information Manual (1997), 8-21: <http://tssflyingclub.org/documents/C182S_POH.pdf>, SHA-256 `6f8ecc3cda71ca2bc0f9a913872cae7c64789396c42c5683cee45dbce52d4897` |
| PA-28 | 24 | none | PA-28-140 Owner's Handbook (NTSB docket): <https://data.ntsb.gov/Docket/Document/docBLOB?ID=19048562&FileExtension=pdf&FileName=PA-28-140+Perf+and+charts-Rel.pdf>, SHA-256 `49b8627b4bf466d51771405cf68f924c1696cf8e59baf3244d873602741e3c18`; PA-28-150/160/180 Owner's Handbook 753-683, p. 27: <https://www.coyoteflight.com/resources/Aircraft_Manuals/Piper_PA-28-180C.pdf>, SHA-256 `c60750810b2f214364cfe27de7f2dc455eff9af83132ffe418ddfd2158531e2b` |
| J-3 Cub | 15 | none | Piper J3C-65 manual, pp. 14, 21-22, as on ManualsLib (<https://www.manualslib.com/manual/4110781/Piper-J3c-65.html>), read 2026-10-13; not downloadable, named |
| Learjet 35A | 156 | fully modulating | Learjet maintenance manual 12-10-05 (NTSB docket), 146-156 psi cold, loaded, basic: <https://data.ntsb.gov/Docket/Document/docBLOB?ID=16400483&FileExtension=pdf&FileName=Maintenance+Manual+Excerpt+-+Tire+Inflation-Rel.pdf>, SHA-256 `25c5725197f4d49f362eddc47fab1c51b7935561d60660505be0f9fa79cc59d6`; anti-skid, 32-43-00: <https://data.ntsb.gov/Docket/Document/docBLOB?ID=40417843&FileExtension=.PDF&FileName=Maintenance+Manual+Excerpts-Master.PDF>, SHA-256 `1bd0d826e2cd1472fec53b442b856cb0723a0923dffd0f31b66652a4a4af4e3a`; "fully modulated", Jane's (<http://janes.migavia.com/usa/learjet/learjet-35a.html>, named) |
| Mosquito FB.VI | 50, **estimate** | none | Her Pilot's Notes give brakes (Dunlop, pneumatic) but no tyre pressure: <https://www.zenoswarbirdvideos.com/Images/Mosquito/MosquitoFB6Manual.pdf>, SHA-256 `6f959cf1ff410096f5764a05107611ab0feddbd414477b154c662c37ce8996fd`. About 10,200 lb a tyre on about 190 square inches, 45 to 60 psi |
| F-15C | 305 | fully modulating (reading) | DRAFT UFC 3-260-02 (Oct 2014) table 4-1a, "F-15" at 81,000 lb: <https://transportation.erdc.dren.mil/triservice/documents/UFC_3-260-02%20-%20Draft%20Oct%202014.pdf>, SHA-256 `09c7cccf75703ee85e0daf906b80204cb1b8566cd80d81a5005d7cbaa2e4397a`; Hydro-Aire Mark III, Crane's brake control overview (<https://www.craneae.com/brake-control-overview>, named) |
| F-22A | 286, **estimate** | fully modulating (reading) | Michelin's rating of her 37x11.5R18, 275 psi unloaded for 36,000 lb, plus 4 per cent loaded: Michelin Aircraft Tire Engineering Data, <https://www.jupitor.co.jp/pdf/michelin_aircraft.pdf>, SHA-256 `0d655970a88f8779c23e336c4bc2d7ee13cad55767571388b3d54ea2d819bccd` |
| F-35B | 300, **estimate** | fully modulating (reading) | Nothing published of her tyre; by the F-15's and F-22's. Honeywell's wheels and brakes brochure C61-1547: <https://aerospace.honeywell.com/content/dam/aerobt/en/documents/landing-pages/brochures/C61-1547-000-000-WheelsAndBrakingSystems-bro.pdf>, SHA-256 `c4ee5bf666ffae08692e1fe4fbb1fb5bf5891bbb55a072b8a9fcb95672b8e35e` |
| B-2A | 224, **estimate** | fully modulating (reading) | Goodyear's rating of her 43x16.0-20, 215 psi unloaded for 38,600 lb, plus 4 per cent loaded: Goodyear Aviation Data Book (6/2018), <https://www.goodyearaviation.com/resources/pdf/databook-6-2018.pdf>, SHA-256 `20171e53fe1c5251c1deb8ddf3325760651829e691c3614d6f917ad2645bcfdf` |

### Each landplane's flap limit speeds (VFE)

Each aircraft file's `flap-limit` lines (src/sim/catalogue.hpp), checked
against every AI take-off by
`no_flap_is_ever_flown_past_its_limit_speed_in_an_ai_take_off`. Only the
figures are taken. **Five are from the aircraft's own manual (and the
F-15C's, whose model has no flaps), the A320's from her type certificate data
sheet, and the A380's from Airbus's pilots' briefing; the 737-300's,
747-400's and 787-8's are from secondary sources**, each named with its
address. Their type certificate data sheets (FAA A16WE revision 64, FAA
A20WE, EASA IM.A.120 issue 30, EASA IM.A.115 issue 30) send every airspeed
limit but VMO/MMO to the flight manual, which Boeing does not publish; so
does the A380's (EASA.A.110 issue 17).

| Aircraft | Limits, knots, by flap | Source |
| --- | --- | --- |
| C172P | 10 deg 108 KCAS; 10 to 30 deg 84 KCAS | Pilot's Operating Handbook, section 2, figure 2-1, airspeed limitations (110 and 85 KIAS), as copied at <https://tx435.cap.gov/media/cms/C172PPOHwoSupplements_0A69C5AA130B9.pdf>, SHA-256 `4d17d416aa9b8a3ec69ed07b988c88399a8ab1b0015148063248040ae5c06bb4` |
| C182S | to 10 deg 137 KCAS; 10 to 20 deg 118; 20 deg to full 100 | Information Manual (1997), section 2, figure 2-1 (140, 120 and 100 KIAS), at <http://tssflyingclub.org/documents/C182S_POH.pdf>, SHA-256 `6f8ecc3cda71ca2bc0f9a913872cae7c64789396c42c5683cee45dbce52d4897` |
| PA-28-180 | every setting 100 (115 mph indicated) | Airplane Flight Manual, PA-28-180, FAA approved 3 August 1962: "Flaps extended 115", the white arc, indicated, "57 to 115 mph (50 to 100 knots)", at <https://www.nehemiahaviation.com/files/pa28flightmanual.pdf>; the Cherokee "E" Owner's Handbook, "Flaps - set (115 MPH MAX)", at <https://www.coyoteflight.com/resources/Aircraft_Manuals/Piper_PA-28-180E.pdf>, SHA-256 `ae20fb9a8a8d88ff0638313d9dd1051519f904de54f05e50be5ec89fd318b2e9` |
| Learjet 35A | 8 deg 200; 20 deg 185; 40 deg 150 (KIAS) | Airplane Flight Manual FM-108, section I, page 1-9, the scan above (SHA-256 `e3e34e6b721854f12c7334b4e8911552eb857360d40bcafade87100919cd3a44`): flaps 1 to 8 degrees 200; 9 to 20 degrees 185 for the serials it names without FCN 85-6, 200 for the rest - the lower taken; 21 to 40 degrees 150 |
| Mosquito FB.VI | to 25 deg 175; fully down, 45 deg, 130 | Pilot's Notes, A.P. 2019E-P.N., part III, maximum speeds: "Flaps not more than 25 deg. down 175", "Flaps fully down 130", at <https://www.zenoswarbirdvideos.com/Images/Mosquito/MosquitoFB6Manual.pdf>, SHA-256 `6f959cf1ff410096f5764a05107611ab0feddbd414477b154c662c37ce8996fd` |
| F-15C | none in her file: "FLAPS 250 Knots", but her model has no flaps | T.O. 1F-15A-1, section V, airspeed limitations, the scan above (its OCR text, `F15 Manual_djvu.txt`); her flaps blow up at about 250 knots (section I) |
| A320 | CONF 1+F (slats 18, flaps 10) 215; 2 (22/15) 200; 3 (22/20) 185; FULL (27/35) 177 (KIAS) | **Type certificate data sheet**: EASA.A.064, issue 62, 26 June 2026, section 1 (A320 series), 10, Airspeed Limits, page 45, <https://www.easa.europa.eu/en/downloads/16507/en>, SHA-256 `957199eed247c3fcfedc193c1d8ad5fee45aa6bc2039693d1118f5b3b538182f`. CONF 1's 230 is slats alone, with no flap here to limit; her model's full flap is 40 degrees (FULL is 27/40 with IAE or LEAP engines) |
| A380 | CONF 1+F (flaps 8) 222; 2 (17) 220; 3 (26) 196; FULL (32) 182 | **Airbus's own briefing, not a limitations document**: A380-800 Flight Deck and Systems Briefing for Pilots, STL 945.1380/05 issue 3 (above), its slats and flaps table, read through the third party's copy at <https://pdfcoffee.com/a380-800-flight-deck-systems-briefing-for-pilots-3-pdf-free.html>, whose table text is scrambled and was matched by position. A simulator community's uncited list, <https://community.infiniteflight.com/t/flap-limits-for-infinite-flight-20-1-edition/453409>, agrees but for FULL, 186; the lower is kept. Her type certificate data sheet, EASA.A.110 issue 17 (<https://www.easa.europa.eu/en/downloads/7309/en>, SHA-256 `fca8e2e6640e0276eeaeec1c22486bf3a9d31a22ae83d585c06429b1dc9cff3c`), refers to the flight manual |
| 737-300 | 1 and 2 deg 230; 5 deg 225; 10 deg 210; 15 deg 195; 25 deg 190; 30 deg 185; 40 deg 158 | **Secondary**: "Boeing 737-300/-400 Limitations", Maximum Flap Operating Speeds, 737-300 column, a virtual airline's compilation for simulator use (Matt Zagoren), <http://edusapco-va.weebly.com/uploads/8/9/7/6/8976510/737limitations.pdf>; flaps 1 and 5 agree with pilots' study cards, <https://brainscape.com/flashcards/flap-gear-speeds-300-400-800-6926814/packs/10535485>. FAA A16WE revision 64 (<https://upload.wikimedia.org/wikipedia/commons/9/94/A16WE_Rev_64.pdf>, SHA-256 `bebd72be8bd647f338b02226b7cc77ffd22d788a67345620e5e21f7992082a7d`) and EASA IM.A.120 issue 30 (<https://www.easa.europa.eu/en/downloads/7297/en>) give none |
| 747-400 | 1 deg 280; 5 deg 260; 10 deg 240; 20 deg 230; 25 deg 205; 30 deg 180 | **Secondary**: pilots' study cards, <https://brainscape.com/flashcards/limitations-9530494/packs/16863123>, and a simulator community's uncited list, <https://community.infiniteflight.com/t/flap-limits-for-infinite-flight-20-1-edition/453409>, which agree |
| 787-8 | 1 deg 250; 5 deg 230; 15 deg 210; 20 deg 210; 25 deg 180; 30 deg 170 | **Secondary**: pilots' study cards, "787 - 8 Flap Placard Speeds", <https://www.brainscape.com/flashcards/limitations-8779923/packs/15020038>; the simulator community's list above gives flaps 15 215, and the lower is taken. EASA IM.A.115 issue 30 (<https://www.easa.europa.eu/en/downloads/7302/en>) gives none |

**None published**, each named in the test: the B-2A and the F-22A (no
flight manual is public), the F-35B (none public, and her model has no
flaps), the J-3 Cub (no flaps). The Short S.23 takes off from water and is
left out; the FlightGear wiki's 100 kt for her flaps fully out was seen only
in a search's summary and is not used.

**Calibrated, not indicated.** The simulation flies calibrated airspeed. The
Cessnas' limits are their handbooks' calibrated figures; the rest are
indicated speeds - the PA-28's 115 mph is her white arc's top, indicated -
taken as calibrated, the difference at these speeds being a few knots at
most and not published for them.

### Thrust reversers: which aircraft have them, how much they reverse, and when they are used

Read by `tools/airliner.py` (the flight models' reverser channel), the
`reversers` line of five catalogue files and `sim/lander.cpp`
(`reverse_thrust`), 2026-10-14. **Two numbers are estimates**: the sleeves'
two-second travel, which no document to hand gives, and the A320's
pivoting doors taken at the cascade's effectiveness. **Taxi speed** is read
as 20 kt over the ground. The Learjet 35A's reversers are an option ("if
installed") her flight manual leaves to a supplement not to hand, and warns
against on slippery runways - so she is given none; the F-15C, F-22A,
F-35B, B-2A, Mosquito and the light aeroplanes have none.

| | |
|---|---|
| Which kind each has | *Aircraft Commerce* no. 92 (2014), "Thrust reverser repair process & economics", p. 48: the sliding sleeve over cascades on the CFM56-3, CF6-80C2 and the Trent family; pivoting doors on the CFM56-5A, -5B and -5C; and "In the case of sliding sleeve and pivoting blocker door types of thrust reverser, only the direction of the bypassed air is reversed, while the direction of core airflow is unchanged". <https://www.aircraft-commerce.com/wp-content/uploads/aircraft-commerce-docs/Maintenance/2014/92_MTCE_C.pdf>, SHA-256 `2278c766e94f7867e48bd707d766bdd4cc1b54d0d4fa2981f94c47b3c3c07621` |
| The A380's, inboard only | Airbus, A380 Aircraft Characteristics, revision 20 (pinned above, SHA-256 `0973c3655f544f92b9a48ec83cc11f9ece7185b7efecb076919611421c59de09`), 2-12-0, "Thrust Reverser": "a standard fixed cascade, translating cowl and blocker door type thrust reverser. It is only installed on the aircraft inboard position nacelles" |
| The A320's | Airbus, A320 Aircraft Characteristics, revision of 15 July 2025 (pinned above, SHA-256 `e1abcf7d7819eba09477416d16a85f244aede1cbe8ff3bb7b5d87772da9f0473`): the CFM56's "thrust reverser system", and its handling figure's "blocker doors" |
| How much a cascade reverses | NASA TM-2000-210300, Asbury and Yetter, *Static Performance of Six Innovative Thrust Reverser Concepts for Subsonic Transport Applications* (2000), p. 21: the baseline cascade's overall effectiveness, reverse force over the forward thrust at the same setting with the core still pushing forward, "is about 0.31, which is typical of cascade thrust reversers". <https://ntrs.nasa.gov/api/citations/20000112934/downloads/20000112934.pdf>, SHA-256 `1ee9e009eb74671bdf35d56c608ca585ee6ac678ac84faaf18398250cef9b307`. A work of the United States government |
| When reverse is credited | FAA AC 25-32 (pinned above, SHA-256 `e9588da75cd51d8f9d3c005eb4d289166b380da3412de366ec8cd553484e82f4`), section 10, "Credit for Reverse Thrust": a time-of-arrival landing distance may include it; the first action no sooner than a second after the touch (10.1.3); interlocks holding the power until the reverser is deployed (10.1.4) |
| That a certified dry distance takes none | IFALPA briefing leaflet 12ADOBL03 (January 2012), *Certified versus advisory landing data on Boeing aircraft*, written with Boeing's flight operations: "the effect of thrust reversers is not included in certified data", and of the flight-test stop, "no reverse thrust is used in this stopping demonstration". <https://ifalpa.org/media/2030/12adobl03-certified-vs-advisory-data-on-boeing-aircraft.pdf>, SHA-256 `1449fb9bf563ed0513b8a2dc9c42e140066163431f0668313e27d6acf2e89869` |
| Boeing's procedure: 60 kt | Boeing, 737 NG Flight Crew Training Manual (30 June 2018), "Reverse Thrust Operation - Landing Roll", as excerpted in the NTSB's docket DCA19MA143, Operational Factors attachment 17: reverse raised "after touchdown, with the thrust levers at idle", maintained "up to maximum, until stopping on the remaining runway is assured", and "Reverse thrust is reduced to idle between 60 KIAS and taxi speed". <https://data.ntsb.gov/Docket/Document/docBLOB?ID=9042979&FileExtension=pdf&FileName=Boeing+Markups+-+Attachment+17+-+Boeing+Flight+Crew+Training+Manual-Rel.pdf>, SHA-256 `146f3b3d8e1e4f0a1e44ae85efc3ed313672354eb1fff1368a39f2b456df4534`. Taken for the 737-300, 747-400 and 787-8 alike |
| Airbus's procedure: 70 kt | TSB Canada, Aviation Investigation Report A05H0002 (Air France A340-313 F-GLZQ, Toronto, 2 August 2005), 1.17.6, the A340's normal landing procedure: idle reverse after main gear touchdown, maximum once the reversers are deployed, "At 70 knots ... the PF will move the thrust levers to idle reverse", stowed at taxi speed; and 1.16, the four engines "stabilized at maximum reverse approximately five seconds" after it was selected. As published by the FAA at <https://www.faa.gov/sites/faa.gov/files/2022-11/a05h0002.pdf>, SHA-256 `5ba0a21b0637878cec58490fcc7a7c8b7c692fb3313d8528f9c6fe8fa449a959`. Taken for the A320 and A380 |
| The Learjet's, if installed | Her flight manual (pinned above, SHA-256 `e3e34e6b721854f12c7334b4e8911552eb857360d40bcafade87100919cd3a44`), 1-14A: "When thrust reversers are installed, refer to the applicable Thrust Reverser Supplement"; and "Thrust reversers (if installed) should be used with extreme caution on slippery surfaces" |
| The F-15C's own wet distance | Her flight manual's figure A8-3 (pinned above, SHA-256 `9978c3220bef95b0b6bc091b1ede6423c6d67b9af8a66394068b158344646c7c`, PDF page 338, rendered at 400 dpi), read through its RCR 16 (WET) reflector at her weight, sea level, standard day and no wind: about 8,200 ft over 50 ft, against 4,200 dry - read from the chart, to perhaps 500 ft. In `assets/figures/f15c.xml` as `<wet_landing_distance>`, times 1.67 as the dry figure is |

## Written here, from no outside source

Some of what ships is this project's own writing rather than anyone else's
data. It is recorded here so that the answer to "where did this come from"
is never silence.

### Squat switches: which aircraft's gear will not retract on the ground

| | |
| --- | --- |
| Source | AOPA, "Retractable landing gear" (<https://www.aopa.org/training-and-safety/students/presolo/topics/retractable-landing-gear>): with weight compressing the squat switch the retraction is disabled, even with the lever moved up; X-Plane's developer notes, "Hydraulic gear systems" (<https://developer.x-plane.com/article/hydraulic-gear-systems/>): almost all retractable gear has squat switches that prevent retraction on the ground, the lever moving but not actuating the gear; for the Mosquito, Aviation Safety Network's entry for FB.VI RS624 (<https://cdn.aviation-safety.net/wikibase/164408>): her geometric locks were designed to keep the undercarriage from retracting on the ground |
| In the repository | `squat-switch` in each retractable aircraft's `assets/aircraft/*.aircraft`, with the source beside it: a fact, not quoted text |
| Use | `sim::Aircraft` holds her gear where it is while any wheel bears weight, whatever her lever says - that much is the sources' (2026-11-29). **This project's choice, not a source's**: for the first second (120 steps) after a start standing on the ground it holds it whether or not a wheel bears weight, as she settles onto her wheels - a real switch is already closed by her standing weight, and the Mosquito's model lifts a wheel for a step there |

### Figures measured from the flight models, where nothing is published

Sixteen figures in `assets/figures/*.xml` carry `from="measured"`, added
2026-09-23. **They are not from any source and no source is named for them.**
They are what this project's own flight models do, measured once and written
down, so that the aeroplanes whose manuals are not public can be taught
something beyond turns - a lesson's reference speed has to come from
somewhere, and inventing one would mean nothing.

| | |
| --- | --- |
| Source | **None.** Each number is a measurement of this project's flight model, taken by the same flights in `src/sim/figures.cpp` that check the published figures |
| What they assert | That the model still does what it did when the number was taken - **not** that the aeroplane does it. A published figure holds the model to the world; a measured figure holds the model to itself |
| Stall speeds, in the landing configuration | 737-300 105.72, 787-8 113.71, A320 113.33, A380 104.86, B-2A 95.42, F-15C 108.40, F-35B 122.24, Short S.23 66.32 KCAS. The F-15C's lift never breaks, as its flight manual's never does, so its stall is where its lift coefficient is first a maximum in the deceleration, as 14 CFR 25.103(b) defines one - at 40 degrees of alpha, where its lift table, NASA TN D-8052's flight data from 16 to 40 degrees, peaks - measured on 2026-10-09 at 108.22, 108.40 and 108.21 from the three entries; it was 151.06, where the stabilator ran out, until its pitching moment was made NASA's, and 112.26, at the 32-degree peak of the table it inherited from JSBSim's f15, until its lift was made TN D-8052's. Its approach and take-off are flown at its manual's speeds, not from this. Each was taken from three entry speeds a comfortable margin above the stall - 160, 200 and 240 knots, and 120 and 160 for the Short S.23 - and varies by at most 1.2 knots between them, so the number is the model's and not the entry's |
| The F-35B's lift-off speed, and the ground roll to it | 189 KCAS and 2,008 ft at its `combat` loading. **Its stall is at 31 degrees of incidence**, with the engine holding up a third of its weight, so the rotation speed the stall would give, 141 knots, cannot be flown on a runway. Held at the take-off autopilot's ten degrees from 100 knots it left the runway at 172 - its minimum unstick speed at that attitude - and the lift-off speed is 1.1 times that, as FAR 25.107 has it at least 110 per cent of the minimum unstick speed. The ground roll is what the `takeoff_ground_roll` flight measures to it |
| Rates of climb, and the speeds they are flown at | 737-300 4,438 ft/min at 260 kt, 787-8 5,457 at 300, A320 5,804 at 300, A380 4,773 at 270, B-2A 8,271 at 230, F-15C 24,569 at 200 (24,556 measured again on 2026-10-02), F-35B 20,390 at 200, Learjet 35A 8,097 at 240. The Learjet is the one of these whose stall speed *is* published, so only its rate of climb is measured. **The F-15C's 200 knots is kept by decision, not by the floor below**: the floor chose it when her stall was 151; with her pitching moment NASA's her stall is 112 and the floor 146, and a climb taught at 146 knots is not one her manual flies |
| How the climbing speed was chosen | The rate was swept from 150 or 200 knots upwards and the speed taken is **the lowest that still climbs within ninety-five per cent of the best rate**, never below 1.3 times the measured stall speed, **and never below a speed the aeroplane can actually be climbed at**. The peak itself is no use: a jet's climb rate goes on rising to speeds it is never operated at - the A320's peaks at 400 knots - and a fighter's is flat within a few per cent over hundreds of knots, so for the F-15C and the F-35B the floor is what chose the speed |
| Why "can actually be climbed at" is a separate condition | The sweep measures the rate at **full throttle**, and a fighter will climb at full throttle from almost any speed. A lesson does not: the autopilot holds a speed *and* a rate of climb, and near the stall it runs out of nose before it runs out of thrust. The F-35B at 160 knots - its 1.3-times-stall floor - pinned the nose at the fifteen degrees it is allowed, sat at nineteen degrees of alpha and sank at 2,000 ft/min. It was the only one of the eight this caught, and its speed is 200 rather than 160 because of it |
| The weight each was measured at | **The stall speed and the rate of climb of a given aeroplane are measured at the same loading** - `landing` for the airliners, `light` for the B-2A, `clean` for the F-15C, `combat` for the F-35B, `standard` for the Short S.23, `landing` for the Learjet 35A - so that a lesson's two speeds describe the same aeroplane on the same flight. A published climbing speed is usually given at a take-off weight and a published stall speed at a landing weight, which is right for a handbook and wrong for a lesson that names both in one exercise. A heavier aeroplane climbs best a little faster than these numbers say |
| Licence | This project's own measurements, GPL-3.0-or-later with the rest |

**The Boeing 747-400 and the Lockheed Martin F-22A have no measured figures
at all, and so are taught only turns.** They have no measured climbing speed
either, and that follows from the stall speed rather than being a second
problem: the climbing speed is floored at 1.3 times the stall speed, so
without one there is nothing to anchor it to. The 747-400's ninety-five per
cent cut lands at 360 knots, within five of its maximum operating speed,
which is not a speed anything climbs at - the floor is what would have stopped
that, and it has no floor. **An aeroplane's reference speeds hang together, and
these two have none of them.**

The stall speed is what neither will give. Measured the way the other eight
were, the same aeroplane came out between 146 and 160 knots (the 747-400) and
between 128 and 149 (the F-22A), depending only on the speed the deceleration
was started from. A number that moves by twenty knots with the approach to it
is not a measurement of anything, and is not written down. The other eight
move by at most 1.2 knots over the same range.

**Making the deceleration stop only on a sustained rise was tried, and made it
worse.** The flight ends when the speed passes three knots above the slowest
seen, and the thought was that a single sample there could be a phugoid rather
than the stall. Requiring two seconds of it changed nothing at all for the
eight that already held still - the same numbers to a hundredth of a knot,
which is what a no-op looks like - and widened the 747-400's spread to 21.8
knots and the F-22A's to 84.3, one run mushing all the way down to 57. The
change was reverted. What those two do near the stall is not a late break in
the measurement; it is the models themselves.

### The aircraft checklists

`assets/aircraft/*.checklist`: a checklist for each of the nine phases of
flight for every aircraft in the roster. **Six of the sixteen are written
from the aeroplane's own handbook; ten are not**, and which is which is
in each file's own header as well as here.

#### The six written from a handbook

| | |
| --- | --- |
| Source | The same handbooks recorded above for these aeroplanes' published figures, read for their normal-procedures sections: the **Cessna 172P** POH and FAA Approved Airplane Flight Manual, 1981 Model 172P, section 4, pages 4-6 to 4-10, as copied at <https://tx435.cap.gov/media/cms/C172PPOHwoSupplements_0A69C5AA130B9.pdf> and <https://www.lsvr.de/de/wp-content/uploads/2019/10/POH-Cessna-172-P-D-EKRM.pdf> (the second read only to settle two figures the first had scanned badly); the **Cessna 182S** POH, section 4, pages 4-11 to 4-17, at <http://tssflyingclub.org/documents/C182S_POH.pdf>; and the **Piper PA-28-180 Cherokee "E"** Owner's Handbook, section III, pages 17 to 23, at <https://www.coyoteflight.com/resources/Aircraft_Manuals/Piper_PA-28-180E.pdf> |
| Source, the other three | The **de Havilland Mosquito FB 6**'s Pilot's Notes, A.P. 2019E-P.N., January 1950, 2nd edition - the same Notes recorded above for its figures - read for its own "PILOT'S CHECK LIST", items 38 to 128 on pages 6 to 10, and Part II paragraphs 37 to 44 for the handling that goes with them, as scanned at <https://www.zenoswarbirdvideos.com/Images/Mosquito/MosquitoFB6Manual.pdf>; and the **McDonnell Douglas F-15C**'s flight manual, T.O. 1F-15A-1 for the F-15A/B/C/D from block 7 up, section II, Normal Procedures, pages 2-7 to 2-12, as scanned at <https://archive.org/details/f-15-manual>; and the **Piper J-3 Cub**'s Owner's Manual for the J3C-65 - again the manual already recorded above for its figures - read for its "Flying Hints", pages 37 to 42, sections A to H, at <https://stpeteair.org/wp-content/uploads/cub_owners_manual.pdf> |
| In the repository | `assets/aircraft/c172p.checklist`, `c182.checklist`, `pa28.checklist`, `mosquito-fb6.checklist`, `f15c.checklist`, `j3cub.checklist`: the items and their figures, in this project's own words and in the handbook's order. None of the handbooks' text, drawings or scans is here |
| Conversions | The PA-28's and the J-3 Cub's handbooks are in miles an hour and their files say so item by item; the Cessnas' speeds are indicated and the simulation reads calibrated, so each band is opened a knot at each end |
| Licence | The words are this project's, GPL-3.0-or-later. Only facts are taken from the handbooks - what to do, in what order, at what figure |

#### The ten that are not

| | |
| --- | --- |
| Source | **None.** They are written for this project, in its own words, following the ordinary practice for each type in the order it is flown. No manual was read for them |
| Where the numbers come from | This project's own published-figure files, `assets/figures/<id>.xml`, whose sources are recorded above; and the flight models themselves wherever the model is what decides - a lever's gate, a flap's travel, an engine's idle |

**Why those ten, one by one**, so that the list accounts for every
aeroplane in it rather than for most of them:

- **no flight manual is public for the B-2A, the F-22A or the F-35B** at all;
- the **737-300**'s, **747-400**'s, **787-8**'s, **A320**'s, **A380**'s and
  **Learjet 35A**'s operating manuals are their operators' and are not
  published;
- the **Short S.23**'s were searched for on 2026-09-22 and none was found:
  the type went out of service in the 1940s and what survives publicly is
  history rather than Imperial Airways' own notes.

**An earlier version of this section named thirteen and explained ten.** The
Mosquito and the F-15C were in the list with no reason given, and both had
manuals that could be had - the Mosquito's were already recorded a few
sections above this one, for its figures. **And the reason given for the J-3
Cub was not a reason**: its manual has no text layer, which stops a text
search and stops nothing else. Its pages were read as pages. All three are now
written from their manuals.

**What none of them is**: a substitute for an aircraft's real checklist, or
airworthy guidance. They exist to teach the simulator's aeroplanes.

### The C172P's learnt landing policy

| | |
| --- | --- |
| Source | **None outside this project.** Trained here by `tools/rl/train.py` on this project's own C172P flight model (`assets/jsbsim`), and written by `tools/rl/export.py`; its header names the seed, the training steps and the package versions |
| In the repository | `assets/rl/c172p-landing.txt`: a small neural network's weights, as text; its header says how it was trained, carried over and chosen, and the SHA-256 of the checkpoint (kept outside the repository) that `tools/rl/export.py` makes it from, deterministically. **The committed scripts cannot train it again**: its reward, its inputs and its fuel (never refilled between episodes) were not what `tools/rl` now has, and training is not reproducible in any case. `tests/data/rl/c172p-landing-parity.txt` is what the scripts recorded of it, for the tests |
| What made it | Python packages used only to train, never built or shipped: jsbsim 1.3.1 (LGPL-2.1), gymnasium (MIT), stable-baselines3 (MIT), PyTorch (BSD-3-Clause) and numpy (BSD-3-Clause), pinned in `tools/rl/requirements.txt` |
| Licence | This project's own, GPL-3.0-or-later with the rest |
| Where it goes | Copied at configure time into `data/rl/` beside the programs |

## Planned sources

These are named in `REQUIREMENTS.md`. Their entries are filled in when they are
first used.

| Source | For | Phase | Terms known now |
| --- | --- | --- | --- |
| Further aircraft: flight models, from JSBSim's or written here from published data | Flight dynamics | 5 | Recorded per model, as above |
| FlightGear aircraft | Visual models | 5 | Mostly GPL; checked per model |
| Cesium ion | Optional visual terrain and imagery | 5b | The user's own account and terms |
| Google Photorealistic 3D Tiles | Optional visual scenery | 5b | The user's own key or Cesium ion token, and Google's terms |

Commercial providers are reached only with the user's own credentials. Nothing
here is cached beyond what a provider's terms allow, and whichever provider is
drawing is credited on screen.

### The aircraft's sounds: FlightGear's recordings

Every sound the window client plays is a recording, played by the mix
(`src/audio/mixer.cpp`) as each aircraft's sound set,
`assets/sound/<id>.sound`, says: its pitch and its volume each by a rule of
the FlightGear sound file it was played by there, as SimGear reckons it
(`src/audio/sound_set.hpp`). The 28 recordings are in
`assets/sound/recordings/`, 9.7 MB, **committed byte for byte as they were
fetched**, each pinned in `assets/sound/recordings/sources.txt` by size,
SHA-256 and the URL it came from; `tools/fetch_sounds.py` fetches each again
and checks it, and a test fails if a committed file is not what is pinned,
a file is not pinned, or a pinned one is played by no set. All are PCM WAV,
one channel, 8 or 16 bits, 8 to 44.1 kHz. The angle of attack a stall
warning sounds at is not in a set: it is read from her flight model's lift
curve (`src/sim/lift_peak.hpp`).

**Each aircraft's own where it is good and may ship; one close to it where
not**, as the item asks ("recordings of each type, or of one close to it"):

| Aircraft | Her engine heard as | Why not her own |
| --- | --- | --- |
| c172p | the c172p team's recording of a real Cessna 172 | - |
| pa28 | the same recording, which FlightGear's PA28 carries as its own | - |
| c182 | the c172p's | her own are FGData's `wasp.wav` and an 8 kHz Continental O-200 |
| j3cub | the c172p's | her own is FGData's `wasp.wav`, 22 kHz and 8-bit |
| 787-8 | her own, Omega95's | - |
| 737-300 | the 787-8's | her sound pack is freeware from avsim.su, which her README doubts is GPL; not shipped |
| a320 | the 787-8's | her CFM56 layers are set by Nasal, and their recording is not credited |
| 747-400 | her own | - |
| a380 | her own, a Trent's loop | - |
| b2 | FGData's fan and the F-22A's jet, as her sound file plays FGData's | her directory has no recordings |
| f15c, f22, f35b | their own | - |
| learjet35a | the Falcon 50's, Garretts of the TFE731's family | FlightGear has no Learjet |
| mosquito-fb6 | her own Merlins | - |
| short_s23 | her own directory's, a Wright Cyclone's (the Boeing 314's) standing for her Pegasus | - |

The air past every aircraft is FGData's `wind1.wav`; light aircraft's flap
motor and stall horn are the c172p's; an airliner's flaps and every
aircraft's touchdown and jet stall warning are the 787-8's; every gear motor
is the Falcon 50's.

**Where each comes from.** FGAddon's Subversion trunk at revision 21588
(`https://svn.code.sf.net/p/flightgear/fgaddon/trunk/Aircraft/<dir>/...?p=21588`,
the revision the visual models are pinned at), the c172p team's repository at
the commit its model is pinned at, and FGData at commit
`7cf0276172b54ae1a3daf7570fdcc770550697e1` (2026-12-30):

"GPL-2.0" below is the GNU GPL version 2 as the source states it: its text,
saying neither "only" nor "or any later version", as the visual models'
entries have it; the Short Empire's sound file says "or later".

| Source | Files (assets/sound/recordings/) | Licence |
| --- | --- | --- |
| c172p team, <https://github.com/c172p-team/c172p>, commit `84477612bba340ab98004a10f8b28a81c18e6169`, `Sounds/` | `c172p-engine.wav`, `c172p-engine-idle.wav`, `c172p-flaps-motor.wav`, `c172p-stall2.wav` | GPL-2.0, the repository's `LICENSE`, as its model's. Its `NEWS.md`: "Better engine sound based on a real recording" |
| FGData, <https://gitlab.com/flightgear/fgdata>, `Sounds/` | `fgdata-wind1.wav`, `fgdata-turbojet_fan.wav` | GPL-2.0: FGData's `LICENSE.md` is the GNU GPL v2, and its README says it is "licensed under the GNU GPL" |
| FGAddon `787-8/Sounds/` | `787-8-whine.wav`, `787-8-jet.wav`, `787-8-Flaps.wav`, `787-8-touchdown.wav`, `787-8-stall.wav` | GPL-2.0, the directory's `COPYING`; `Authors.txt`: "Omega95: ... Sounds" |
| FGAddon `747-400/Sounds/` | `747-400-FGOS_744Run.wav` | GPL-2.0, the directory's `COPYING` |
| FGAddon `A380/Sounds/` | `a380-trent_04_loop_mono.wav` | GPL, on FGAddon's project-wide requirement, as the A380's model (below); no licence file |
| FGAddon `F-15/Sounds/` | `f15c-jet-intake-air.wav`, `f15c-engine-jet-exhaust.wav`, `f15c-jet-whine.wav` | GPL, on FGAddon's requirement, as the F-15C's model; its README credits Richard Harrison |
| FGAddon `Lockheed-Martin-FA-22A-Raptor/Sounds/` | `f22-engine-jet-1.wav` | GPL, on FGAddon's requirement, as the F-22A's model |
| FGAddon `F-35B/Sounds/Samples/` | `f35b-engine-intake.wav`, `f35b-engine-exhaust.wav`, `f35b-engine-lowfreq.wav` | GPL-3.0, the directory's `License.txt` verbatim |
| FGAddon `Falcon-50/Sounds/` | `falcon50-running.wav`, `falcon50-running2.wav`, `falcon50-gears.wav` | GPL-2.0, the directory's `COPYING` |
| FGAddon `mosquito/Sounds/` | `mosquito-merlin_rpm1.wav`, `mosquito-spita.wav`, `mosquito-merlin_rpm4.wav` | GPL, on FGAddon's requirement; no licence file, `mosquito-set.xml` names Ludovic Brenta and Detlef Faber |
| FGAddon `Short_Empire/Sounds/` | `short_s23-engine_running.wav`, `short_s23-engine_idle.wav` | GPL, on FGAddon's requirement: its sound file says "licensed under the GPL version 2 or later", and the recordings are not credited |

**On FGAddon's requirement alone** - the A380's, F-15's, F-22A's, Mosquito's
and Short Empire's recordings - the recordings ship on the footing their
directories' models do, which the project owner decided on 2026-09-20; that
decision was for the models, and its reach to their recordings is put to the
owner in this item's pull request.

**Which rules are not FlightGear's**, each named in its set: a volume's
factor below 0 is taken from its offset here, a fade of this project's,
where SimGear adds it (the B-2's fan, at full there, fades here); the
c172p's idle fades from 700 to 1,100 RPM, where hers is faded by Nasal; the wind's least
volume is 0, not 0.03, so that still air is silent; volumes FlightGear sets
by thrust, manifold pressure or its JSBSim systems follow her throttle; a
jet's recordings that follow N2 follow her N1; the Mosquito's three Merlins
fade across from idle to high, where her file plays all three at full; and
the touchdown is as loud as her sink, a quarter at least and full at 10 ft/s.
