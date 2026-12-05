# A shot's wait for its terrain, closed on its figures

**What was asked.** Nightly 46900189473's window client kept while away
waited 285 s for its terrain (linux-debug ASan, four tests at once,
lavapipe), and a cold shot here 133 s. Verification: measured cold and warm,
release and debug, the time placed in fetch, decode or upload, and fixed or
named.

**What now holds.** The two causes placed on 2026-12-03 are both fixed by
their own items: the DEM's whole files (#503, only the blocks read are
fetched) and the build from the DEM, which #503 also cut (the decompressing
was most of it; 2026-12-05-tiles-built-from-the-dem-closed-on-ranged-reads.md).
What is left of a cold wait is the DEM's ranged requests, made one at a time
on a new connection each. That is named, a Phase 15 item. Imagery decoding,
meshing and uploads stay under half a second in every case below.

## Debug, on CI: the 285 s test, read from the nightly

Nightly 47448069037 (main at ded372ef, with #503), linux-debug ASan, the
nightly's "The figures said" step. `client kept while away`, five repeats of
each case:

| case | waits | where it went |
|---|---|---|
| build, first (imagery cold) | 33.9 s | 79 imagery fetches from the network, the longest 17.4 s; DEM's files 12.0 s; 150 tiles built 24.3 s |
| build, repeats | 5.0 to 8.7 s | tiles built, all of it; no network |
| pass (DEM warm) | 4.6 to 10.4 s | tiles built, all of it; 0 to 4 network fetches |

The worst is 33.9 s, against 285 s. The DEM-only terrain shot with its
imagery refused, in the same nightly (20 runs, four shards): 16.4 to 21.9 s
on a shard's first run (the DEM fetched in 14.3 to 17.0 s), 1.3 to 5.5 s
after.

## Release and debug, here

This WSL machine, the c172p at Sydney, `glideslope --headless --no-sound
--gpu-driver vulkan --size 480x300 --shot .. --view cockpit --shot-at 1200`.
Cold is a scratch `GLIDESLOPE_CACHE` with only the geoid's zip and the
runways in it. Release: main at c6e681d5, run 2026-12-05, one cold run and
then three warm runs on the same cache:

| run | wait | DEM fetched | tiles built | network fetches |
|---|---|---|---|---|
| cold | 56.6 s | 43.8 s | 176 in 44.4 s | 78, 157.2 s summed, the longest 3.8 s |
| warm 1 | 3.3 s | 0.0 s | 183 in 0.5 s | 12 imagery, the longest 2.9 s |
| warm 2 | 2.0 s | 0.0 s | 184 in 0.5 s | 8 imagery, the longest 1.6 s |
| warm 3 | 0.6 s | 0.0 s | 183 in 0.5 s | none |

The cold run's tiles-built time includes the waits on the DEM's ranges, which
are fetched as they are built. Warm runs 1 and 2 waited on imagery that the
cold run had not kept yet. Debug here, after #503: 2.1 and 2.3 s for one
client with the DEM kept, 3.6 to 3.9 s for four at once (from the 2026-12-05
tiles-built status file). Cold debug was not run here: it is CI's above,
where the DEM fetch is 12 to 17 s. That is accepted for this item because
the cold wait's cost is the network's, which a debug build does not change;
release here shows it.

## Named, not fixed

**The DEM's ranges, one at a time.** 43.8 of the release cold wait's 56.6 s
is 16 ranged requests of a mebibyte or less, each on a new connection to the
bucket in Frankfurt, 2.7 s each (2026-12-05-the-client-fetches-only-the-dems-blocks.md).
Reusing connections, or asking for every cell's first range at once, would
take most of it. That is its own Phase 15 item; a cold start is once per
machine and region.

The state hash does not move: no code changed.
