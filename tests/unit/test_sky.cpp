#include "harness.hpp"

#include "world/metar.hpp"
#include "world/sky.hpp"
#include "world/weather.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

using glideslope::test::check;
using glideslope::world::Metar;
using glideslope::world::parse_metar;

namespace {

constexpr double metres_per_foot = 0.3048;

bool near(double a, double b, double tolerance) {
    return std::abs(a - b) <= tolerance;
}

} // namespace

GLIDESLOPE_TEST(a_reports_cloud_is_drawn_as_decks_at_its_heights_and_cover) {
    using glideslope::world::cloud_decks;
    // Albuquerque's thunderstorm, recorded: scattered cumulonimbus at 3,600 ft,
    // broken at 4,600 and overcast at 10,000, over a station 1,631 m up.
    const Metar abq = parse_metar("SPECI KABQ 180759Z COR 18027G37KT 3SM VCTS +RA BR "
                                  "SCT036CB BKN046 OVC100 18/16 "
                                  "A3039");
    const auto decks = cloud_decks(abq, 1631.0);
    check(decks.size() == 4, "three decks, and the cumulonimbus's anvil");
    check(near(decks[0].base_m, 1631.0 + 3600.0 * metres_per_foot, 1e-9) &&
              near(decks[0].top_m, 11000.0 - 2700.0, 1e-9) && decks[0].cumulonimbus &&
              near(decks[0].cover, 3.5 / 8.0, 1e-12),
          "the scattered cumulonimbus: its base the report's above the station, its "
          "tower to its anvil 2,700 m under the tropopause, 3.5 eighths");
    check(decks[3].anvil && !decks[3].cumulonimbus && near(decks[3].base_m, 8300.0, 1e-9) &&
              near(decks[3].top_m, 11000.0, 1e-9) &&
              near(decks[3].cover, 1.0 - (4.5 / 8.0) * (4.5 / 8.0), 1e-12) &&
              decks[3].noise == 0,
          "its anvil: from the tower's top to the tropopause, of the tower's pattern");
    check(decks[1].noise == 1 && decks[2].noise == 2,
          "the other decks' patterns their own, as before the anvil");
    check(near(decks[1].base_m, 1631.0 + 4600.0 * metres_per_foot, 1e-9) &&
              near(decks[1].top_m - decks[1].base_m, 300.0, 1e-9) &&
              near(decks[1].cover, 6.0 / 8.0, 1e-12),
          "the broken layer: 300 m deep, six eighths");
    check(near(decks[2].cover, 1.0, 0.0), "the overcast: all of the sky");
    check(near(glideslope::world::haze_top_m(decks, 1631.0), 1631.0 + 1000.0, 1e-9),
          "the haze to 1,000 m above the station, under cloud higher than that");

    // Mount Washington in fog, the sky obscured 100 ft up: the haze stops there.
    const Metar mwn =
        parse_metar("METAR KMWN 180751Z 30035G44KT 1/16SM FG VV001 07/07");
    const auto fog = cloud_decks(mwn, 1910.0);
    check(fog.size() == 1 && near(fog[0].cover, 1.0, 0.0) &&
              near(fog[0].base_m, 1910.0 + 30.48, 1e-9) &&
              near(glideslope::world::haze_top_m(fog, 1910.0), 1910.0 + 30.48, 1e-9),
          "an obscured sky is a deck at its vertical visibility, and the haze stops "
          "under it");
    check(
        cloud_decks(parse_metar("METAR UUEE 171600Z 19004MPS CAVOK 18/09 Q1012"), 190.0)
            .empty(),
        "CAVOK has no cloud to draw");
}

GLIDESLOPE_TEST(a_decks_pattern_covers_as_much_of_the_sky_as_its_eighths_say) {
    using glideslope::world::CloudPattern;
    for (const double cover : {1.5 / 8.0, 3.5 / 8.0, 6.0 / 8.0}) {
        const CloudPattern pattern(0xc10d, 0, cover);
        // A grid of its own, finer and offset from the one the pattern's level
        // was found on.
        int cloudy = 0;
        int count = 0;
        bool bounded = true;
        for (double north = -49871.0; north < 50000.0; north += 237.0) {
            for (double east = -49903.0; east < 50000.0; east += 237.0) {
                const double d = pattern.density(east, north);
                bounded = bounded && d >= 0.0 && d <= 1.0;
                cloudy += d > 0.5 ? 1 : 0;
                ++count;
            }
        }
        const double share = static_cast<double>(cloudy) / count;
        check(bounded, "density is between 0 and 1");
        check(near(share, cover, 0.03), "a deck of " + std::to_string(cover * 8.0) +
                                            " eighths is cloud over " +
                                            std::to_string(share * 8.0) + " eighths");
    }
    const CloudPattern one(7, 0, 0.75);
    const CloudPattern again(7, 0, 0.75);
    const CloudPattern other_deck(7, 1, 0.75);
    int same = 0;
    int differs = 0;
    for (int i = 0; i < 1000; ++i) {
        const double e = i * 97.0 - 40000.0;
        const double n = i * 53.0 - 20000.0;
        same += one.density(e, n) == again.density(e, n) ? 1 : 0;
        differs +=
            (one.density(e, n) > 0.5) != (other_deck.density(e, n) > 0.5) ? 1 : 0;
    }
    check(same == 1000, "the same seed and deck draw the same cloud");
    check(differs > 100, "another deck's cloud is elsewhere: " +
                             std::to_string(differs) + " of 1000 places differ");
    check(CloudPattern(7, 0, 1.0).density(123.0, 456.0) == 1.0 &&
              CloudPattern(7, 0, 0.0).density(123.0, 456.0) == 0.0,
          "overcast is cloud everywhere, and no cover none");
}

GLIDESLOPE_TEST(a_reports_visibility_and_precipitation_are_drawn_as_it_gives_them) {
    using glideslope::world::drawn_visibility_m;
    using glideslope::world::Precipitation;
    using glideslope::world::precipitation_of;
    check(drawn_visibility_m(
              parse_metar("METAR EGPH 180820Z 24013G23KT 9999 FEW024 13/10 "
                          "Q1004")) == 40000.0,
          "10 km or more is drawn as 40 km");
    check(drawn_visibility_m(
              parse_metar("METAR ZBAA 171600Z 11003MPS 2800 BR BKN030 23/20 "
                          "Q1018")) == 2800.0,
          "2,800 m is 2,800 m");
    check(near(drawn_visibility_m(
                   parse_metar("METAR KMWN 180751Z 30035G44KT 1/16SM FG VV001 "
                               "07/07")),
               1609.344 / 16.0, 1e-9),
          "a sixteenth of a mile is 100.6 m");
    check(drawn_visibility_m(
              parse_metar("METAR KCQC 180853Z AUTO 26016G29KT SCT017 BKN028 "
                          "OVC110 14/12 A3048")) == 40000.0,
          "no visibility reported is drawn as 40 km");

    const auto abq = precipitation_of(parse_metar(
        "SPECI KABQ 180759Z COR 18027G37KT 3SM VCTS +RA BR SCT036CB 18/16 A3039"));
    check(abq.what == Precipitation::rain && abq.intensity == 1,
          "VCTS +RA BR: heavy rain here, the thunderstorm in the vicinity passed over");
    const auto jac = precipitation_of(parse_metar(
        "METAR KJAC 180856Z AUTO 30006KT 10SM -RA BKN075 OVC095 09/08 A3030"));
    check(jac.what == Precipitation::rain && jac.intensity == -1, "-RA: light rain");
    check(
        precipitation_of(parse_metar("METAR NZCH 171600Z AUTO 34002KT 0300 FZFG VV001 "
                                     "M01/M01 Q1004"))
                .what == Precipitation::none,
        "freezing fog falls as nothing");
    check(precipitation_of(
              parse_metar("METAR XXXX 181200Z 00000KT 2000 SHSN OVC010 M02/M03 "
                          "Q1000"))
                  .what == Precipitation::snow,
          "snow showers: snow");
    check(precipitation_of(
              parse_metar("METAR XXXX 181200Z 00000KT 4000 VCSH BKN020 10/08 "
                          "Q1010"))
                  .what == Precipitation::none,
          "showers in the vicinity fall elsewhere");
}

GLIDESLOPE_TEST(a_deck_drifts_with_the_wind_aloft_at_its_middle_or_else_the_metars) {
    using glideslope::world::cloud_decks;
    using glideslope::world::deck_drift;
    using glideslope::world::WindsAloft;
    // From the west at 12 kt: towards the east at 6.173 m/s.
    const Metar west = parse_metar("METAR NZHA 180800Z 27012KT 9999 BKN015 14/10 Q1016");
    const auto decks = cloud_decks(west, 100.0);
    const auto d = deck_drift(decks.front(), west, nullptr);
    check(near(d.east_mps, 12.0 * 1852.0 / 3600.0, 1e-9) && near(d.north_mps, 0.0, 1e-9),
          "from 270 at 12 kt the deck drifts east at 6.173 m/s");
    // From the north-east: towards the south-west.
    const Metar north_east = parse_metar("METAR NZHA 180800Z 04520KT 9999 BKN015 14/10 Q1016");
    const auto ne = deck_drift(decks.front(), north_east, nullptr);
    check(ne.east_mps < 0.0 && ne.north_mps < 0.0 && near(ne.east_mps, ne.north_mps, 1e-9) &&
              near(std::hypot(ne.east_mps, ne.north_mps), 20.0 * 1852.0 / 3600.0, 1e-9),
          "from 045 the deck drifts south-west at the wind's speed");
    // Variable, and calm: nowhere.
    const Metar variable = parse_metar("METAR NZHA 180800Z VRB03KT 9999 BKN015 14/10 Q1016");
    const auto v = deck_drift(decks.front(), variable, nullptr);
    check(v.east_mps == 0.0 && v.north_mps == 0.0, "a variable wind carries no drift");
    // Aloft: the wind at the deck's middle, between two levels, not the
    // METAR's. The deck is 557.2 to 857.2 m above sea level (1,500 ft over
    // 100 m), its middle 707.2 m: halfway between levels at 407.2 and 1,007.2
    // m, so halfway between their winds.
    WindsAloft aloft;
    aloft.levels.push_back({950.0, 407.2, 0.0, 10.0, 15.0});
    aloft.levels.push_back({900.0, 1007.2, 6.0, 16.0, 12.0});
    const auto a = deck_drift(decks.front(), west, &aloft);
    check(near(a.east_mps, 13.0, 1e-6) && near(a.north_mps, 3.0, 1e-6),
          "the deck drifts with the winds aloft at its middle height, halfway between two levels");
}

GLIDESLOPE_TEST(a_decks_outline_runs_where_its_density_crosses_the_level_and_nowhere_else) {
    using glideslope::world::outline;
    // A cone, 1 at the middle and falling 1/40 a cell: the level of a half
    // crosses it on a circle of 20 cells around the middle.
    constexpr int size = 64;
    std::vector<double> cone(static_cast<std::size_t>(size) * size);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            cone[static_cast<std::size_t>(y) * size + static_cast<std::size_t>(x)] =
                1.0 - std::hypot(x - 31.5, y - 31.5) / 40.0;
        }
    }
    const auto lines = outline(cone, size, 0.5);
    double worst = 0.0;
    double length = 0.0;
    for (const auto& l : lines) {
        worst = std::max({worst, std::abs(std::hypot(l.x0 - 31.5, l.y0 - 31.5) - 20.0),
                          std::abs(std::hypot(l.x1 - 31.5, l.y1 - 31.5) - 20.0)});
        length += std::hypot(l.x1 - l.x0, l.y1 - l.y0);
    }
    check(!lines.empty() && worst < 0.01,
          "every end of the cone's outline is on its circle of 20 cells, within 0.01");
    check(near(length, 2.0 * 3.14159265358979323846 * 20.0, 0.5),
          "the outline goes once round the circle: its length its circumference within 0.5");
    // Everywhere above the level, or below it: no outline.
    check(outline(std::vector<double>(16, 1.0), 4, 0.5).empty() &&
              outline(std::vector<double>(16, 0.0), 4, 0.5).empty(),
          "a grid all cloud or all clear has no outline");
    // A saddle: opposite corners cloud. Its centre, their mean, decides which
    // pair the lines join: the two in, 0.9 and 0.8 against 0.1 and 0.1, are
    // joined across it, the lines cutting off the two clear corners.
    const auto joined = outline({0.9, 0.1, 0.1, 0.8}, 2, 0.45);
    // The same, the two in weaker than the centre needs: each cut off.
    const auto apart = outline({0.6, 0.1, 0.1, 0.5}, 2, 0.45);
    const auto cuts_corner = [](const std::vector<glideslope::world::Outline>& ls, double cx,
                                double cy) {
        for (const auto& l : ls) {
            if (std::hypot(l.x0 - cx, l.y0 - cy) < 1.0 && std::hypot(l.x1 - cx, l.y1 - cy) < 1.0 &&
                (l.x0 == cx || l.y0 == cy) && (l.x1 == cx || l.y1 == cy)) {
                return true;
            }
        }
        return false;
    };
    // Row by row: (0,0) 0.9, (1,0) 0.1; (0,1) 0.1, (1,1) 0.8.
    check(joined.size() == 2 && cuts_corner(joined, 1.0, 0.0) && cuts_corner(joined, 0.0, 1.0),
          "a saddle whose centre is cloud has its lines cut off its clear corners");
    check(apart.size() == 2 && cuts_corner(apart, 0.0, 0.0) && cuts_corner(apart, 1.0, 1.0),
          "a saddle whose centre is clear has its lines cut off its cloudy corners");
}

GLIDESLOPE_TEST(a_cumulonimbus_spreads_into_an_anvil_over_all_of_its_tower_and_past_it) {
    using glideslope::world::cloud_decks;
    using glideslope::world::CloudPattern;
    using glideslope::world::deck_drift;
    using glideslope::world::WindsAloft;
    const Metar storm =
        parse_metar("METAR NZHA 180800Z 27012KT 9999 FEW030CB 14/10 Q1016");
    const auto decks = cloud_decks(storm, 100.0);
    check(decks.size() == 2 && decks[0].cumulonimbus && decks[1].anvil,
          "a few cumulonimbus: its tower and its anvil");
    // A base so high its tower would be shallower than 6,000 m below the
    // tropopause: its top 6,000 m above its base instead.
    const auto high = cloud_decks(
        parse_metar("METAR XXXX 180800Z 27012KT 9999 FEW200CB 14/10 Q1016"), 100.0);
    // Two cumulonimbus: each its own tower and its own anvil, at the same
    // heights, each anvil of its own tower's pattern - between them over both.
    const auto two = cloud_decks(
        parse_metar("METAR XXXX 180800Z 27012KT 9999 FEW025CB SCT040CB 14/10 Q1016"), 100.0);
    check(two.size() == 4 && two[0].cumulonimbus && two[1].cumulonimbus && two[2].anvil &&
              two[3].anvil && two[2].noise == 0 && two[3].noise == 1 &&
              two[2].base_m == two[3].base_m && two[2].top_m == two[3].top_m,
          "two cumulonimbus: two towers, and an anvil of each one's pattern at the same heights");
    check(near(high[1].top_m, high[0].base_m + 6000.0, 1e-9) &&
              near(high[0].top_m, high[1].top_m - 2700.0, 1e-9),
          "a high cumulonimbus is 6,000 m deep, its anvil the top 2,700 m");

    const CloudPattern tower(0xc10d, decks[0]);
    const CloudPattern anvil(0xc10d, decks[1]);
    // A 250 m grid over the 120 km square the pattern's level is found on:
    // everywhere the tower is, the anvil is at least as thick; and each is as
    // much of the sky as its cover.
    constexpr int size = 480;
    std::vector<int> cell(static_cast<std::size_t>(size) * size, 0);
    int under_tower = 0;
    int under_anvil = 0;
    int thinner = 0;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double e = (x - size / 2) * 250.0 + 17.0;
            const double n = (y - size / 2) * 250.0 + 29.0;
            const double t = tower.density(e, n);
            const double a = anvil.density(e, n);
            thinner += a < t ? 1 : 0;
            under_tower += t > 0.5 ? 1 : 0;
            under_anvil += a > 0.5 ? 1 : 0;
            cell[static_cast<std::size_t>(y) * size + static_cast<std::size_t>(x)] =
                t > 0.5 ? 1 : 0;
        }
    }
    constexpr double places = static_cast<double>(size) * size;
    check(thinner == 0, "the anvil is nowhere thinner than its tower: " +
                            std::to_string(thinner) + " of 230400 places are");
    check(near(under_tower / places, 1.5 / 8.0, 0.03) &&
              near(under_anvil / places, 1.0 - (6.5 / 8.0) * (6.5 / 8.0), 0.03),
          "the tower is " + std::to_string(under_tower / places) + " of the sky and the anvil " +
              std::to_string(under_anvil / places));
    // The towers' cells, each the cloud joined to itself, those wholly inside
    // the grid: their size as the diameter of a circle of the same area,
    // weighted by area - the size of the cell over a place under one.
    double weighted = 0.0;
    double area = 0.0;
    int cells = 0;
    std::vector<std::size_t> stack;
    for (std::size_t start = 0; start < cell.size(); ++start) {
        if (cell[start] != 1) {
            continue;
        }
        std::size_t count = 0;
        bool inside = true;
        cell[start] = 2;
        stack.push_back(start);
        while (!stack.empty()) {
            const std::size_t at = stack.back();
            stack.pop_back();
            ++count;
            const int x = static_cast<int>(at % size);
            const int y = static_cast<int>(at / size);
            inside = inside && x > 0 && y > 0 && x < size - 1 && y < size - 1;
            for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= size || ny >= size) {
                    continue;
                }
                const auto next =
                    static_cast<std::size_t>(ny) * size + static_cast<std::size_t>(nx);
                if (cell[next] == 1) {
                    cell[next] = 2;
                    stack.push_back(next);
                }
            }
        }
        if (inside) {
            const double a = static_cast<double>(count) * 250.0 * 250.0;
            weighted += a * 2.0 * std::sqrt(a / 3.14159265358979323846);
            area += a;
            ++cells;
        }
    }
    const double diameter = weighted / area;
    std::printf("towers: %d cells, %.0f m across, weighted by area, %.0f m deep\n", cells,
                diameter, decks[0].top_m - decks[0].base_m);
    const double depth = decks[0].top_m - decks[0].base_m;
    check(cells >= 20 && diameter >= 0.75 * depth && diameter <= 1.5 * depth,
          std::to_string(cells) + " towers, " + std::to_string(diameter) + " m across, " +
              std::to_string(depth) + " m deep: a storm's stem, about as wide as it is deep");

    // As one storm, the anvil drifts with its tower's middle, not its own.
    WindsAloft aloft;
    aloft.levels.push_back({700.0, 3000.0, 0.0, 10.0, 0.0});
    aloft.levels.push_back({300.0, 9500.0, 0.0, 40.0, 0.0});
    const auto t = deck_drift(decks[0], storm, &aloft);
    const auto a = deck_drift(decks[1], storm, &aloft);
    check(t.east_mps == a.east_mps && t.north_mps == a.north_mps && t.east_mps > 10.0 &&
              t.east_mps < 40.0,
          "the anvil drifts with its tower");
}
