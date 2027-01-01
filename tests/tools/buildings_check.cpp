// buildings_check - a shot of a city shows its buildings.
//
//   glideslope_buildings_check WITH.bmp WITHOUT.bmp DIFFERENCE.bmp MIN_SHARE
//
// **The same view, shot twice**: once with the world's buildings and once
// with `--buildings off`. Every pixel that differs between them is one a
// building covered, since nothing else in the two differs; and the credits
// along the bottom differ by the buildings' line alone.
//
// **What is held.** The credits are read back off both frames (gfx::read_text):
// the DEM's notice and the buildings' credit on WITH, the DEM's notice alone
// on WITHOUT - so the credit is on screen where buildings are drawn and only
// there. Above the credits, at least MIN_SHARE of WITH's pixels must differ
// from WITHOUT's by more than 24 in some channel - the buildings seen, not a
// pixel or two - and DIFFERENCE is written: what differs white, the rest
// black, for looking at. Both frames without imagery (`--imagery off`), so
// that the credits are the DEM's and the buildings'.
//
// Exits 0 when they hold, 1 when they do not, and 2 when it cannot read what
// it was given.

#include "gfx/hud.hpp"
#include "gfx/renderer.hpp"
#include "world/buildings.hpp"
#include "world/dem.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

[[noreturn]] void fail(const std::string& why) {
    std::fprintf(stderr, "buildings_check: %s\n", why.c_str());
    std::exit(1);
}

glideslope::gfx::Frame load(const char* path) {
    SDL_Surface* loaded = SDL_LoadBMP(path);
    if (loaded == nullptr) {
        std::fprintf(stderr, "buildings_check: cannot read %s: %s\n", path, SDL_GetError());
        std::exit(2);
    }
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (rgba == nullptr) {
        std::fprintf(stderr, "buildings_check: cannot convert %s: %s\n", path, SDL_GetError());
        std::exit(2);
    }
    glideslope::gfx::Frame frame;
    frame.width = rgba->w;
    frame.height = rgba->h;
    frame.rgba.resize(static_cast<std::size_t>(rgba->w * rgba->h) * 4);
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row = static_cast<const std::uint8_t*>(rgba->pixels) + y * rgba->pitch;
        std::copy(row, row + rgba->w * 4, frame.rgba.begin() + static_cast<long>(y) * rgba->w * 4);
    }
    SDL_DestroySurface(rgba);
    return frame;
}

// The credits read off a frame, as many lines as `expected` and one more,
// held to them; the layout's top row, above which the scene is.
int hold_credits(const glideslope::gfx::Frame& frame, const std::vector<std::string>& credits,
                 const char* which) {
    const auto expected = glideslope::gfx::credit_lines(credits, frame.width);
    const auto layout = glideslope::gfx::credit_layout(frame.width, frame.height, expected.size());
    const auto shown = glideslope::gfx::read_text(frame, layout, expected.size() + 1,
                                                  glideslope::gfx::credit_columns(frame.width));
    for (std::size_t i = 0; i < shown.size(); ++i) {
        const std::string want = i < expected.size() ? expected[i] : "";
        std::printf("%s credit: %s\n", which, shown[i].c_str());
        if (shown[i] != want) {
            fail(std::string(which) + "'s credit line " + std::to_string(i + 1) + " reads \"" +
                 shown[i] + "\", not \"" + want + "\"");
        }
    }
    return layout.top;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fprintf(stderr, "usage: glideslope_buildings_check WITH.bmp WITHOUT.bmp "
                             "DIFFERENCE.bmp MIN_SHARE\n");
        return 2;
    }
    const glideslope::gfx::Frame with = load(argv[1]);
    const glideslope::gfx::Frame without = load(argv[2]);
    const double min_share = std::atof(argv[4]);
    if (with.width != without.width || with.height != without.height) {
        fail("the two frames are not the same size");
    }
    const std::string dem(glideslope::world::copernicus_dem_notice);
    const int top = std::min(
        hold_credits(with, {dem, std::string(glideslope::world::buildings_credit)}, "with"),
        hold_credits(without, {dem}, "without"));

    glideslope::gfx::Frame difference = with;
    std::size_t differ = 0;
    const std::size_t compared = static_cast<std::size_t>(top) * static_cast<std::size_t>(with.width);
    for (std::size_t p = 0; p < static_cast<std::size_t>(with.width * with.height); ++p) {
        int most = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            most = std::max(most, std::abs(int{with.rgba[p * 4 + c]} - int{without.rgba[p * 4 + c]}));
        }
        const bool changed = p < compared && most > 24;
        for (std::size_t c = 0; c < 3; ++c) {
            difference.rgba[p * 4 + c] = changed ? 255 : 0;
        }
        difference.rgba[p * 4 + 3] = 255;
        if (changed) {
            ++differ;
        }
    }
    glideslope::gfx::save_bmp(difference, argv[3]);
    const double share = static_cast<double>(differ) / static_cast<double>(compared);
    std::printf("buildings_check: %zu of %zu pixels above the credits differ, %.1f%%; at least "
                "%.1f%% held\n",
                differ, compared, 100.0 * share, 100.0 * min_share);
    if (share < min_share) {
        fail("the buildings cover too little of the frame to have been drawn");
    }
    return 0;
}
