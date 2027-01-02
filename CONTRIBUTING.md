# Contributing

Bug reports, fixes and features are welcome. Glideslope is one person's
project, so an answer can take a while.

**A bug** goes in an [issue](https://github.com/GavinMGlynn/glideslope/issues/new/choose).
**A way to attack a server or a player** does not: see [`SECURITY.md`](SECURITY.md).
**An idea** is best as an issue before any code.
[`docs/REQUIREMENTS.md`](docs/REQUIREMENTS.md) records what has been decided
and why, and some things are left out on purpose: there is no scoring, no
replay that proves a result and no deterministic simulation.

## Build it

```sh
git clone --recurse-submodules https://github.com/GavinMGlynn/glideslope.git
cd glideslope
git config core.hooksPath .githooks
cmake --preset linux-debug          # or macos-debug, windows-debug
cmake --build --preset linux-debug -j8
ctest --preset linux-debug -j4
```

You need CMake 3.28 and a C++20 compiler: GCC 14, Clang 19, Xcode 16, or Visual
Studio 2022 17.9. The configure refuses anything older, or 32-bit, and says
so. The first one builds Cesium Native's dependencies, which takes most of an
hour once. On Linux it also needs Perl's `IPC::Cmd`, NASM, make, autoconf,
autoconf-archive, automake and libtool.

The whole test suite takes hours. To run part of it, name what you changed:
`ctest --preset linux-debug -R flaps`. Tests download terrain and weather,
and one that cannot says it was skipped. None needs a key.

## What a change needs

[`CLAUDE.md`](CLAUDE.md) is the full set of rules. It is written for whoever
is writing the code, person or AI assistant. The ones that matter most:

- **A test, named as a sentence** that states the fact it pins:
  `a_cessna_at_full_power_climbs_near_its_published_rate`. Break the code on
  purpose and see the test fail before you trust it.
- **No warnings.** They are errors in every build.
- **The simulation draws nothing.** `src/sim/` may not include anything that
  draws, plays sound or reads a device. The configure checks.
- **A figure has a source.** An aircraft's numbers come from a published
  document, and the change says which.
- **No keys or tokens**, in code, tests, logs or screenshots.
- **Third-party data comes with its licence**, recorded in
  [`docs/ASSETS.md`](docs/ASSETS.md).

If your change alters what works, add a short file to `docs/status/` saying
what now works and how you checked it, and update `docs/PROJECT_STATUS.md`.

## Send it

Fork, work on a branch, and open a pull request against `main`. A draft runs a
shorter CI. Marking it ready runs every platform, and **CI passed** must be
green before it merges. Your branch is rebased onto `main`, not merged.

By sending a change you agree that it is licensed as the project is,
[GPL-3.0-or-later](LICENSE).
