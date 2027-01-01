# Where a flying boat can be taught on lakes (2027-01-01)

Phase 15's "A flying boat taught on a lake among hills". The S.23's lessons
need 3,000 m of water from where she is, and no land past either end of it
above 20:1 for eight miles (`sim::water_lane`, 2026-12-18). How often that
refuses a lake was not known. It is now: **on 54 lakes among hills, at 15% of
the places on them**, and told why each time.

## The share refused

Every place a kilometre apart on the water of 60 lakes in nine regions, to
15 km from a place named on each, was asked for a lane by the server's own
rule, over the collision ground: 17,172 places. 54 of the lakes are among
hills; six are in low country, to compare.

- **Among hills, 2,082 of 13,554 places are refused, 15.4%.** All but 19 are
  for ground past the ends of every lane of water; 19 have no 3,000 m of
  water any way.
- **It is the lake that decides, not the place.** The middle lake refuses
  20% of its places; 19 of the 54 refuse under a tenth, 21 over half.
- **Seven refuse everywhere**: Brienz, Como, Crater Lake, Hornindalsvatnet,
  Iseo, Thun and Towada, all in steep country. Four more refuse over nine
  tenths: Tay, Windermere, Manapouri and Chelan.
- In low country 8 of 3,618 places are refused.

| Region | Lakes | Places | Refused | Share | Each lake's share |
| --- | --- | --- | --- | --- | --- |
| Scotland, the English Lakes and Norway | 8 | 528 | 204 | 39% | Hornindalsvatnet 100%, Tay 93%, Windermere 93%, Tinnsja 80%, Lomond 59%, Tyrifjorden 28%, Ness 26%, Mjosa 8% |
| New Zealand | 8 | 1,464 | 483 | 33% | Manapouri 94%, Wanaka 71%, Hawea 67%, Wakatipu 60%, Te Anau 36%, Tekapo 11%, Pukaki 7%, Taupo 5% |
| The Alps | 12 | 1,680 | 467 | 28% | Como 100%, Thun 100%, Brienz 100%, Iseo 100%, Lucerne 80%, Maggiore 73%, Annecy 65%, Zurich 15%, Garda 6%, Geneva 2%, Neuchatel 2%, Constance 0% |
| The Rockies and Sierra | 8 | 1,558 | 371 | 24% | Crater 100%, Chelan 98%, Kootenay 55%, Tahoe 20%, Jackson 19%, Okanagan 17%, Flathead 12%, Yellowstone 6% |
| East Asia | 4 | 937 | 187 | 20% | Towada 100%, Toba 27%, Inawashiro 12%, Biwa 1% |
| The Andes | 7 | 2,688 | 319 | 12% | Todos Los Santos 89%, Nahuel Huapi 37%, General Carrera 16%, Villarrica 10%, Llanquihue 1%, Argentino 1%, Titicaca 0% |
| Africa | 4 | 2,640 | 39 | 1% | Kivu 4%, Malawi 1%, Tanganyika 0%, Tana 0% |
| West Asia | 3 | 2,059 | 12 | 1% | Van 2%, Issyk Kul 0%, Sevan 0% |
| Low country, to compare | 6 | 3,618 | 8 | 0% | Vanern 1%, Balaton 1%, Ladoga 0%, Michigan 0%, Okeechobee 0%, Victoria 0% |

The lakes were chosen by name, large and well known, before any was asked.
Six of the places named on them were first on land and were moved onto the
water.

## How to ask

`glideslope_cli lakes FILE [REGION]` reads a list of lakes, here
`tests/data/lakes.txt`, and prints each lake, each region and the whole:
places, taught, and refused by reason. It fetches only the ranges of the DEM
it reads, and a second run of all 60 took 7 s. A place not on water is named
and the run fails once the rest are counted. The walk over a lake is
`sim::lake_places`.

## Verification

- The figures above: a release build on this machine, over Copernicus
  GLO-30 and its water mask, every region's lakes in one run.
- `every_place_on_a_lake_is_asked_for_a_lane_and_refused_for_its_own_reason`:
  three made lakes whose counts are worked by hand - open sea to 3 km, 29
  places all taught; 2,800 m across, 5 all too short; 8 km across and walled,
  49 all refused for the ground, a second lake 12 km off not counted - and a
  place on land is no lake.
- `the_cli_counts_where_a_flying_boat_could_be_taught_on_real_lakes_and_names_a_place_on_land`:
  Brienz refused everywhere, Annecy in part, each lake's places its taught
  and its refused, a place on land named and the run failed.
- **Deliberate bugs**, each turning the first red, then reverted: land joined
  to the lake (709 places of 5); every refusal counted too short (49 of 49);
  only the places north and south asked (7 of 29). And each turning the
  second red: a place on land not failing the run; the region asked for
  ignored; every place counted taught. With Brienz kept and the network cut,
  it is skipped, and failed where the network is required.

## Not shown

- **She is not taught on the lakes that refuse her.** Nearly every refusal
  is for ground a steeper approach might clear; none was built, the item
  asking for the share or the approach.
- The sample is of 60 large lakes, not of every lake: small ones have no
  3,000 m of water at all.
- Her take-off and her circuit's turns are not part of the rule. It looks
  along the lane and 100 m either side, not at the hills beside the lake.
