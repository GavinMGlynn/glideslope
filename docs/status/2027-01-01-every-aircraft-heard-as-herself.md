# Every aircraft heard as herself (2027-01-01)

**The item stays open**: five directories' recordings ship on FGAddon's
project-wide GPL, as their models do, and that is the owner's to confirm
(below, Not shown).

Phase 15's "Every aircraft heard as herself". Every sound the window client
made was synthesised: a fundamental and three harmonics for an engine, a
sine for a motor, noise for the wind. Now every sound is a recording,
FlightGear's, of each aircraft or of one close to her. Each is played as the
FlightGear sound file that plays it there plays it. The synthesiser is gone.

## What now works

- **28 recordings, committed as fetched** (`assets/sound/recordings/`,
  9.7 MB):
  - Each is pinned in `sources.txt` by size, SHA-256 and URL.
  - They come from FGAddon at revision 21588, where the visual models are
    pinned, the c172p team's repository at its model's commit, and FGData
    at a pinned commit.
  - `tools/fetch_sounds.py` fetches each again and checks it; with
    `--check`, it holds the committed files to their pins.
  - Sources, licences and the choice for each aircraft are in
    `docs/ASSETS.md`.
  - The 737-300's own sound pack is freeware, not GPL, and is not shipped.
  - FlightGear has no Learjet, so the Learjet 35A is heard as the Falcon
    50. The S.23's directory carries a Wright Cyclone's recordings for her
    Pegasus.
- **A sound set is its recordings and their rules** (`audio/sound_set.hpp`):
  - Each line gives a role, a recording, and how its pitch and its volume
    follow her drive (RPM or N1), its logarithm, her throttle, her
    airspeed, her sink, or nothing.
  - The figures are FlightGear's, reckoned as SimGear reckons a pitch: the
    factor times the figure, held between a least and a most (none where
    the most is 0), then added to the offset, or taken from it for a factor
    below 0. The offset is 1 where a file gives none, or misspells it.
  - A volume is reckoned the same and then held to at most 1, as SimGear
    holds it. A volume's factor below 0 is a fade of this project's:
    SimGear adds such a factor to the offset. The c172p's idle, the
    Mosquito's cross-fade and the B-2's fan use one, each saying so; in
    FlightGear the B-2's fan stays at full.
  - Every pitch is held between 0.01 and 2, as SimGear's sample holds it.
    That is why the Falcon 50's `running.wav` plays at 2: her file's
    `1 + 0.2 × N1` can never be below it.
  - An engine may have several recordings: an idle and a running one, or a
    jet's whine, roar and rumble together.
  - Where a set departs from its FlightGear file, the set says so, and
    `ASSETS.md` lists each departure:
    - The c172p's idle fades from 700 to 1,100 RPM; her own fade is set by
      Nasal.
    - The wind's least volume is 0, so still air is silent.
    - Volumes FlightGear sets by thrust or manifold pressure follow the
      throttle.
    - Recordings FlightGear pitches by N2 are pitched by N1.
    - The Mosquito's three Merlins cross-fade by RPM. Her file plays all
      three at full volume at once, which drowned her gear, flaps and
      touchdown.
- **The mix plays recordings** (`audio/mixer.hpp`):
  - Each recording is looped, resampled by its pitch times its own rate
    over the mix's, between its two neighbouring samples.
  - Pitch and volume move to what the rule says over 20 ms.
  - The touchdown plays once from its start, as loud as her sink.
  - The sum is scaled by 0.35 to full scale.
  - Another aircraft is heard through her own engine recordings at her set's
    drive.
- **WAV files are read here** (`audio/recording.hpp`): 8- or 16-bit PCM, one
  channel or two mixed down, their chunks walked past LIST and others.

## Verification

- `every_aircrafts_engine_heard_on_the_dummy_driver_rises_in_pitch_with_her_rpm`:
  - All sixteen aircraft are flown 15 s at the shut levers and 15 s at
    full.
  - Every engine recording, for every engine, is played at the pitch her
    set's rule gives at the drive her flight model reports, within 0.5%.
    At least one is higher at full, none lower, and the mix is above
    -40 dBFS.
  - The c172p's recording, for example, runs from 0.32 to 1.21.
- `a_recordings_tone_is_heard_at_its_own_pitch_times_her_rules_at_every_rpm`:
  a 441 Hz tone recorded at 22,050 samples a second, pitched 0.0005 a RPM,
  is heard at 220.5, 441 and 661.5 Hz within a bin at 1,000, 2,000 and 3,000
  RPM.
- `a_rule_is_reckoned_as_simgear_reckons_it_in_every_case_a_set_uses`: ten
  cases worked by hand, a pitch's as SimGear reckons it and a volume's fade
  as this project's; the log figure; the pitch's hold at 0.01 and 2; and a
  volume past 1 held at 1.
- `every_recording_is_committed_as_fetched_pinned_and_played_by_a_set`:
  - All 28 are as pinned.
  - None is there unpinned.
  - Every one a set names is pinned.
  - Every pinned one is played by some set.
- `a_touchdown_is_heard_from_its_first_sample_at_its_own_pitch_and_loudness`:
  the 256 frames from the step she touches are her touchdown recording's
  first 256 samples, to a part in a million.
- `a_wav_of_every_kind_the_recordings_are_reads_back_its_samples`:
  - 8- and 16-bit, one and two channels, past a padded LIST chunk.
  - Six kinds refused.
  - Every cut before the samples refused.
  - A data chunk longer than its file read to the file's end.
- The sound tests that were there still hold their claims on the recordings:
  - silent with engines stopped, heard idling;
  - every event heard from its step, a tenth of the rest at least;
  - another aircraft louder nearer and on her side;
  - the stall warning's angle;
  - a bounce after a quarter second;
  - every landing heard from its step;
  - a mix made faster than it is played trimmed.
- The wind test's claim is now the rule's. The wind is louder at each
  20 kt step wherever her rule rises. Where it is held at its most
  (FlightGear's wind1.wav, 0.25 from 167 kt), it stays within a tenth of
  the level before and is never silent.
- **Deliberate bugs**, each turning its test red, then reverted:

  | Bug | Test that failed |
  | --- | --- |
  | a negative factor added, not taken | a rule is reckoned as SimGear reckons it (a pitch's) |
  | a volume past 1 not held | a rule is reckoned as SimGear reckons it |
  | the touchdown begun at pitch 0 | a touchdown is heard from its first sample...: 1 of 256 frames |
  | a most of 0 taken as a most | a rule is reckoned as SimGear reckons it |
  | the recording's rate left out of the step | a recording's tone is heard at its own pitch...: 0 of 3 |
  | 8-bit samples read unsigned as signed | a WAV of every kind...: 8-bit samples |
  | a chunk's padding byte not skipped | a WAV of every kind... |
  | a stopped engine's recordings played | every aircraft heard with her engines stopped... is silent |
  | the wind at a fixed volume | the wind heard grows louder with airspeed... |
  | the touchdown looped | every aircraft heard with her engines stopped... (J-3 Cub, Mosquito) |
  | a byte of a committed recording changed | every recording is committed as fetched...: 27 of 28 |

## Found on the way

- The first sets played the c172p's 7.5 s tyre screech at every
  touchdown. The J-3 Cub and the Mosquito settle onto their wheels at the
  start, and were still screeching in the second the silence test
  measures. Every touchdown is now the 787-8's short one.
- With the Mosquito's three Merlins all at full volume, her flaps were 0.03
  of the rest of the mix and her touchdown 0.04, under the tenth the events
  test holds. They now cross-fade.
- The first WAV reader ran past the end of a file whose last chunk was
  odd-sized, padding and all: AddressSanitizer found it.

## Not shown

- **The licence footing of five directories' recordings is the owner's to
  confirm**: the A380's, F-15's, F-22A's, Mosquito's and Short Empire's.
  They have no licence file and ship on FGAddon's project-wide GPL
  requirement, as their models do on the owner's decision of 2026-09-20.
  That decision was made for the models.
- FGData and most directories are GPL-2.0, in a GPL-3.0-or-later
  repository, as the visual models already are.
- No engine start, shut-down, afterburner or reverser is heard. The mix is
  told nothing of them.
- A jet's roar FlightGear plays by N2 is played by N1.
- Nobody has listened to it here. The tests measure pitch and level, not
  whether it sounds like the aeroplane.
