# A week of Windows configures on main, every one under 3 minutes (2026-12-12)

**The item.** A Windows configure on CI sometimes took 30 minutes in vcpkg,
even after an exact hit on its binary cache. Two changes were made:

- vcpkg is fetched from the runner's own copy where that copy has the
  pinned commit;
- packages are restored from GitHub Packages.

What it still owed was a week of runs on main.

**The week.** Every CI run on main from 2026-12-04 18:36 to 2026-12-11
12:56 UTC: 28 runs, 20 on a merge and 8 scheduled.

- One run, a merge's, was cancelled before its Windows builds.
- That leaves 27 runs, each with three Windows builds: 81 configures, all
  of them successful. Each was timed from its "configure" step's start and end in
GitHub's job record.

| Preset | Configures | Least | Median | Most |
|---|---|---|---|---|
| windows-debug | 27 | 81 s | 104 s | 164 s |
| windows-release | 27 | 85 s | 105 s | 128 s |
| windows-clang | 27 | 94 s | 129 s | 169 s |

Every one of the 81 is under 3 minutes; the slowest was windows-clang's,
169 s, in run 47399476138.

**Verification.** The item's own: every Windows configure whose vcpkg cache
hit takes under 3 minutes, over a week of runs on main. Which of them hit
was not read from their logs. It need not be: all 81 took under 3 minutes,
hit or not, so no configure that hit can have been slower.

**Not claimed.**
- **A new runner compiler.** None came in the week, so a rebuild was not
  seen. That rebuild is the item above it in the plan, still owed.
- **Pull requests' configures.** They were not counted; the item asks for
  main's.
