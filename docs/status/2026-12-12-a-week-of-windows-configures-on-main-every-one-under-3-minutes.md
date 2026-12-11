# A week of Windows configures on main, every one under 3 minutes (2026-12-12)

**The item.** A Windows configure on CI sometimes took 30 minutes in vcpkg,
even after an exact hit on its binary cache. Two changes were made:

- vcpkg is fetched from the runner's own copy where that copy has the
  pinned commit;
- packages are restored from GitHub Packages.

What it still owed was a week of runs on main.

**The week.** Every completed CI run on main from 2026-12-04 18:36 to
2026-12-11 12:56 UTC: 25 runs, each with three Windows builds, 75
configures. Each was timed from its "configure" step's start and end in
GitHub's job record.

| Preset | Configures | Least | Median | Most |
|---|---|---|---|---|
| windows-debug | 25 | 81 s | 106 s | 164 s |
| windows-release | 25 | 85 s | 105 s | 128 s |
| windows-clang | 25 | 94 s | 129 s | 169 s |

Every one of the 75 is under 3 minutes; the slowest was windows-clang's,
169 s, in run 47399476138.

**Verification.** The item's own: every Windows configure whose vcpkg cache
hit takes under 3 minutes, over a week of runs on main. All 75 did, hit or
not, so no hit was missed by being slow.

**Not claimed.**
- **A new runner compiler.** None came in the week, so a rebuild was not
  seen. That rebuild is the item above it in the plan, still owed.
- **Pull requests' configures.** They were not counted; the item asks for
  main's.
