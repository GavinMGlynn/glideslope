# Thermals rise only from land (2027-01-01)

The first part of Phase 15's "Thermals from the ground beneath them, and lee
waves trapped under a stable layer". Thermals had risen as strongly over the
sea as over land. Now none rises from open water.

The item stays open: **lee waves trapped under a stable layer are not
built.** The terrain's lift is still linear theory with one buoyancy
frequency, seen along the wind only.

## What now works

- **A thermal rises only where its foot was land when it began**
  (`world::ThermalFeet`, world/lift.hpp):
  - Each thermal in the seeded grid knows when it was born (`Thermal::born_s`).
  - Where the pattern stood then, carried back by the drift, is the place
    asked of the ground. If that is open water, the thermal does not rise.
  - Once risen, it is carried on for the rest of its twenty minutes wherever
    the wind takes it, as a thermal off a coast is carried out to sea.
- **The sink between thermals thins with them.** Allen's sink is the air
  sinking as much as the thermals raise, so where fewer thermals rise there
  is less of it:
  - Each cell's share of the sink is 1 if its thermal rose from land and 0
    if not.
  - It is eased between one generation and the next as the one fades and the
    next grows, so the share is the same from either side of the change.
  - A place takes the shares of the four cells about it bilinearly, so
    crossing a coast steps nothing.
  - Over all land the sink is exactly as before.
- **Open water is the Copernicus water body mask's ocean and lakes**, read
  by the air's own ground on the server and every client
  (`frontend::air_water`):
  - A runway is land, as in the collision ground.
  - A river is land: a thermal's foot is wider than most rivers the mask
    marks.
  - The sea, which has no tiles, is open water.
- **The air's tile fetcher fetches the masks too** (`world::TilesAhead`):
  - A mask is asked for on its own, after any heights asked before it.
  - A mask is 80 to 160 KB, against a height tile's 20 MB or so.
  - A mask that cannot be fetched fails on its own; the heights are had
    without it. Its count is apart from the tiles' (`water_fetched`,
    `water_failed`).
  - Until a place's mask is had, the place is taken as land, as before.
  - A mask is asked for only when the weather has thermals. As with the
    heights, the cells within 0.01 degrees of the place are all asked of,
    since near a cell's edge the next cell's mask is read.
- `glideslope_cli selftest`'s hash cannot move: the simulation links no
  `world/` code (cmake/Layering.cmake). It is 5b8493497b1073e2 here.
- Without a water check, as in a flight with no ground, thermals rise from
  everywhere, as before.

## Verification

- `thermals_rise_only_from_land_and_across_the_coast_the_air_steps_nothing`
  (test_lift.cpp) uses a coast through the pattern's origin, with the wind
  carrying the thermals 3 m/s out to sea:

  | Over | What the air does | Measured |
  |---|---|---|
  | The sea, farther than a thermal is carried in its life | Neither rises nor sinks, exactly | 0 m/s at most, at every point |
  | The land, two cells from the coast | The thermals' air without the coast, exactly | 0 m/s apart |
  | The sea just off the coast | Thermals carried off the coast still rise | 9,836 of 327,665 points over 0.5 m/s |
  | Across the coast, in metre steps | Under 0.1 m/s a metre, the thermals' own bound | 0.053 m/s |
  | Over it, a second at a time, coast through a cell, no drift | No more than the thermals' lives change it with no coast, plus 0.005 m/s | 0.0256 against 0.0265 |

  - Each block is a 3-cell square, every 20 m, at five heights, every five
    minutes for an hour. The test asserts each was asked at every point.
  - The time walk covers every point 0.1 of a cell apart over 4 by 3 cells,
    every second for 1,500 s: 1,906,500 seconds walked. The test asserts
    that within it a cell's thermals turned between land and sea: twice.
  - The metre walk's count is asserted exactly.
- `on_a_convective_day_off_sydney_no_thermal_rises_over_the_sea`
  (test_same_air.cpp) goes through `frontend::air_water` over the
  downloaded Sydney tile and its mask:
  - **The air's water against the mask**: at 10,000 points 0.0096 degrees
    apart, clear of the tile's edges, the mask has 5,641 ocean, 225 lake,
    213 river and 3,921 none.
    The air's water is ocean or lake at every one, and every kind was met.
  - **A cell whose mask is not cached** is not had. Its mask was asked for
    alone, once, was refused, and failed on its own; the cached tile's
    heights were had without it.
  - **The afternoon**: 33 C at Sydney, thermals over 850 m deep, drifting
    east out to sea. Every two minutes for an hour, from 300 to 800 m:
    - over the Tasman, 28 km and more offshore, at 74,400 places and moments,
      the air neither rises nor sinks, exactly;
    - over the land north-west of the airport it rises up to 3.09 m/s, and
      at 74,119 of 74,400 it is exactly as with no water said. The rest are
      near the mask's lakes.

Seen failing on deliberate bugs, then reverted:

| Deliberate bug | What failed |
|---|---|
| The sink not thinned | Far out at sea the air sank 0.123 m/s |
| The sink's share not eased between generations | Over the coast the air stepped 0.128 m/s in a second, against 0.027 with no coast |
| A thermal's foot taken where it is now, not where it began | Far inland the air was 3.43 m/s from the thermals' without the coast |
| The sink's share taken from the nearest cell, not bilinearly | Across the coast the air stepped 0.128 m/s in a metre |
| A river taken as open water | 217 of 10,000 points not the mask's ocean and lakes (at the first spacing, 0.01 degrees) |
| The weather not passing the water on | Over the Tasman the air moved 2.47 m/s |

## Not shown

- **Lee waves trapped under a stable layer**: not built. This is the rest of
  the item.
- **Land is all alike.** A thermal rises as strongly from a forest, a town or
  a wet field as from dry stubble. Only open water stops one.
- **A thermal's foot is one place**: the mask's nearest sample under its
  centre, where it began. A thermal born on a beach rises; one born a sample
  offshore does not.
- **Over the sea near the coast the air still sinks** where thermals carried
  off the land rise, as their share of the sink comes with them.
- **A mask arriving in flight steps the air.** Until it is had a place is
  land, and when it comes a thermal over water stops at once. The terrain's
  lift fades in when its tiles arrive (`GroundLift`); the thermals do not.
- **How long the water costs a step is not measured.** Each sample asks the
  mask up to 17 times: nine thermals' feet, and two each for four cells'
  shares.
