# The buildings' memory across a city (2027-01-01)

Phase 15's "The buildings' memory over a flight across a city". Tiles of
buildings past 6 km from the eye were let go, but no test flew past them.
Now one does, and **the client's memory stays level across Sydney**.

## The flight

The terrain screen's eye, flown from Bondi to Penrith, 56 km at 300 m
(`--route`), which now waits at each place for its buildings as well as its
terrain: the same tiles are had however slow the machine. At its end the
client says what the buildings held.

| | |
| --- | --- |
| Tiles had | 158, 716 MB of meshes |
| Let go | 131, 618 MB |
| Held at once, at most | 30 tiles, 192 MB |

The most the whole process held, sanitized, in each 8 km from the start: 887,
937, 966, 970, 974, 970 and 974 MiB. The first 8 km are the city's centre
arriving.

## Verification

- `an_eye_flown_low_across_sydney_keeps_its_memory_level_as_buildings_come_and_go_on_<driver>`:
  at least 100 tiles had and 300 MB let go; at most 45 tiles and 256 MiB held
  at once; and the process's most over the last 16 km at most 128 MiB above
  its most from 8 to 24 km. Here 8 MiB above, in 74 s sanitized; 56 MiB below
  in a release build. On Windows debug, 5 MiB above on Direct3D 12 and
  46 MiB below on Vulkan.
- **Deliberate bugs**, each turning it red, then reverted: tiles never let go
  (158 held, none let go); tiles let go and their meshes left on the GPU (the
  counts unchanged, the process up 392 MiB); the eye not waiting for
  buildings (none had at all).
- `an_eye_flown_from_sydney_to_melbourne_sees_terrain_all_the_way_on_vulkan`
  passes as before, in 18 s.

## Not shown

- **The process holds more than its buildings do.** About 400 MiB of what it
  holds after the first tiles is memory the C library keeps once freed: with
  glibc told to hand large blocks back (`MALLOC_MMAP_THRESHOLD_=131072`) a
  release build's flight held 590 to 625 MiB from 8 km on, and 979 to 1,022
  without. It does not grow, and was left.
- **From cold it is slow where the network is.** On the Windows development
  machine the first flights, downloading the city as they went, two at once,
  took 687 s and 772 s; with it kept, 90 s.
- macOS's growth is not yet measured: CI flies it there first, on Metal.
