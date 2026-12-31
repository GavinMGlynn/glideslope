// glideslope_sky_check - what a frame of the weather shows.
//
//   glideslope_sky_check FRAME.bmp cloud|sky|whiteout|ground
//   glideslope_sky_check FRAME.bmp cloud|sky centre
//   glideslope_sky_check FRAME.bmp rain DRY.bmp
//   glideslope_sky_check FRAME.bmp between FROM.bmp TO.bmp
//   glideslope_sky_check FRAME.bmp shaft DRY.bmp ALPHA
//   glideslope_sky_check FRAME.bmp silhouette CLEAR.bmp DEGREES
//   glideslope_sky_check FRAME.bmp streaks DRY.bmp LEAST
//
// FRAME is what `glideslope --screen terrain --imagery off --metar ... --shot`
// wrote; the rows the DEM's notice is drawn on, along its bottom, are left
// out. Every other pixel is judged by its colour alone:
//
//   cloud     at least 95% of them grey - no channel more than 20 from another
//             - as a cloud's base, and the haze, are;
//   sky       at least 95% of them blue - blue at least 60 above red - as a
//             clear sky is;
//   whiteout  at least 99% of them within 4 of the frame's median in every
//             channel, and that grey: inside cloud, nothing is seen;
//   ground    at least 30% of them greener than blue by 10 or more, as the
//             ground tinted by height below 1,000 m is: it is seen;
//   rain      at least 0.3% and at most 30% of them differ from DRY, the same
//             view with nothing falling, by more than 10 in a channel, and
//             most of those are lighter: the streaks.
//   between   where FRAME is on the way from FROM to TO, the same view in two
//             skies: at each pixel whose colours there are 30 or more apart
//             (as a distance in RGB), how far along the line from FROM's
//             colour to TO's FRAME's lies, 0 at FROM and 1 at TO; the median
//             said, which must be strictly between - 0.05 to 0.95 - over at
//             least half of the pixels: neither the one sky nor the other.
//   shaft     a rain shaft over the middle tenth of the frame: at each of its
//             pixels whose colour in DRY, the same view with nothing falling,
//             is 30 or more from the cloud base's (gfx::cloud_base), how far
//             FRAME's lies along the line from DRY's to the cloud base's, 0
//             at DRY and 1 at the cloud base; the median, over at least half
//             of those pixels, within 0.05 of ALPHA - the shaft's alpha, a
//             wall of the base's colour laid over what is behind it.
//   silhouette  where a cloud's top is seen against the sky, the frame shot
//             looking level: in each column of the middle tenth of the frame,
//             the highest pixel that differs from CLEAR, the same view with no
//             cloud, by more than 30 in a channel, as degrees up from level
//             through the camera's 60-degree field (gfx::Camera); the median
//             over the columns, every one of which must have one, within 1.0
//             of DEGREES - four pixels of a 240-pixel frame.
//   streaks   rain streaks seen far off: in each column, each run of pixels
//             one after another lighter than in DRY, the same view with
//             nothing falling, is a streak seen; those one or two pixels
//             long, at least LEAST of them. A streak 0.6 m long is that short
//             only beyond 0.6 m times the focal length over 2.5 pixels: 50 m
//             in a 240-pixel frame, past the 40 m box about the eye.
//
// With `centre`, cloud and sky judge the middle tenth of the frame's width
// and height alone, about the line of sight: what is straight ahead.
//
// Exits 0 if the frame shows it, 1 with the numbers if not, 2 on bad
// arguments.

#include "gfx/hud.hpp"
#include "gfx/renderer.hpp"
#include "gfx/sky.hpp"
#include "world/dem.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

[[noreturn]] void fail(const std::string& why, int status = 1) {
    std::fprintf(stderr, "glideslope_sky_check: %s\n", why.c_str());
    std::exit(status);
}

glideslope::gfx::Frame load(const char* path) {
    SDL_Surface* loaded = SDL_LoadBMP(path);
    if (loaded == nullptr) {
        fail(std::string("cannot read ") + path + ": " + SDL_GetError(), 2);
    }
    SDL_Surface* rgba = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(loaded);
    if (rgba == nullptr) {
        fail(std::string("cannot convert ") + path + ": " + SDL_GetError(), 2);
    }
    glideslope::gfx::Frame frame;
    frame.width = rgba->w;
    frame.height = rgba->h;
    frame.rgba.resize(static_cast<std::size_t>(rgba->w * rgba->h) * 4);
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row =
            static_cast<const std::uint8_t*>(rgba->pixels) + y * rgba->pitch;
        std::copy(row, row + rgba->w * 4,
                  frame.rgba.begin() + static_cast<long>(y) * rgba->w * 4);
    }
    SDL_DestroySurface(rgba);
    return frame;
}

bool grey(const std::uint8_t* p) {
    const int r = p[0];
    const int g = p[1];
    const int b = p[2];
    return std::max({std::abs(r - g), std::abs(g - b), std::abs(r - b)}) <= 20;
}

} // namespace

int main(int argc, char** argv) {
    const std::string kind = argc >= 3 ? argv[2] : "";
    const bool rain = kind == "rain" && argc == 4;
    const bool between = kind == "between" && argc == 5;
    const bool shaft = kind == "shaft" && argc == 5;
    const bool silhouette = kind == "silhouette" && argc == 5;
    const bool streaks = kind == "streaks" && argc == 5;
    const bool centre = argc == 4 && std::string(argv[3]) == "centre" &&
                        (kind == "cloud" || kind == "sky");
    if (!rain && !centre && !between && !shaft && !silhouette && !streaks &&
        !(argc == 3 && (kind == "cloud" || kind == "sky" || kind == "whiteout" ||
                        kind == "ground"))) {
        std::fputs("usage: glideslope_sky_check FRAME.bmp cloud|sky|whiteout|ground\n"
                   "       glideslope_sky_check FRAME.bmp cloud|sky centre\n"
                   "       glideslope_sky_check FRAME.bmp rain DRY.bmp\n"
                   "       glideslope_sky_check FRAME.bmp between FROM.bmp TO.bmp\n"
                   "       glideslope_sky_check FRAME.bmp shaft DRY.bmp ALPHA\n"
                   "       glideslope_sky_check FRAME.bmp silhouette CLEAR.bmp DEGREES\n"
                   "       glideslope_sky_check FRAME.bmp streaks DRY.bmp LEAST\n",
                   stderr);
        return 2;
    }
    const glideslope::gfx::Frame frame = load(argv[1]);

    // Above the DEM's notice.
    const auto notice = glideslope::gfx::credit_lines(
        {glideslope::world::copernicus_dem_notice}, frame.width);
    const int rows =
        glideslope::gfx::credit_layout(frame.width, frame.height, notice.size()).top;
    const auto pixels = static_cast<std::size_t>(rows * frame.width);
    if (pixels == 0) {
        fail("the notice fills the frame");
    }
    // The pixels judged: every one above the notice, or the middle tenth.
    std::vector<std::size_t> judged;
    const bool middle = centre || shaft;
    const int x0 = middle ? frame.width * 9 / 20 : 0;
    const int x1 = middle ? frame.width * 11 / 20 : frame.width;
    const int y0 = middle ? frame.height * 9 / 20 : 0;
    const int y1 = middle ? std::min(rows, frame.height * 11 / 20) : rows;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            judged.push_back(static_cast<std::size_t>(y * frame.width + x));
        }
    }
    if (judged.empty()) {
        fail("the notice covers what is judged");
    }
    const char* of = centre ? "of the frame's middle" : "of the frame";
    const auto share = [&](auto&& is) {
        std::size_t n = 0;
        for (const std::size_t i : judged) {
            n += is(&frame.rgba[i * 4]) ? 1u : 0u;
        }
        return static_cast<double>(n) / static_cast<double>(judged.size());
    };

    if (kind == "cloud") {
        const double s = share(grey);
        std::printf("grey, as cloud: %.2f%% %s (at least 95%%)\n", 100.0 * s, of);
        if (s < 0.95) {
            fail("the frame is not cloud");
        }
    } else if (kind == "sky") {
        const double s = share([](const std::uint8_t* p) { return p[2] - p[0] >= 60; });
        std::printf("blue, as sky: %.2f%% %s (at least 95%%)\n", 100.0 * s, of);
        if (s < 0.95) {
            fail("the frame is not clear sky");
        }
    } else if (kind == "ground") {
        const double s = share([](const std::uint8_t* p) { return p[1] - p[2] >= 10; });
        std::printf("green, as the ground: %.2f%% of the frame (at least 30%%)\n",
                    100.0 * s);
        if (s < 0.30) {
            fail("the frame does not show the ground");
        }
    } else if (kind == "whiteout") {
        std::array<std::uint8_t, 3> median{};
        for (std::size_t c = 0; c < 3; ++c) {
            std::vector<std::uint8_t> values(pixels);
            for (std::size_t i = 0; i < pixels; ++i) {
                values[i] = frame.rgba[i * 4 + c];
            }
            std::nth_element(values.begin(),
                             values.begin() + static_cast<long>(pixels / 2),
                             values.end());
            median[c] = values[pixels / 2];
        }
        const double s = share([&](const std::uint8_t* p) {
            for (std::size_t c = 0; c < 3; ++c) {
                if (std::abs(p[c] - median[c]) > 4) {
                    return false;
                }
            }
            return true;
        });
        std::printf("within 4 of the median %d,%d,%d: %.2f%% of the frame (at least "
                    "99%%)\n",
                    median[0], median[1], median[2], 100.0 * s);
        if (s < 0.99 || !grey(median.data())) {
            fail("the frame is not a whiteout");
        }
    } else if (shaft) {
        const glideslope::gfx::Frame dry = load(argv[3]);
        if (dry.width != frame.width || dry.height != frame.height) {
            fail("the frames are not the same size");
        }
        char* end = nullptr;
        const double alpha = std::strtod(argv[4], &end);
        if (end == argv[4] || *end != '\0' || alpha < 0.0 || alpha > 1.0) {
            fail(std::string("not an alpha: ") + argv[4], 2);
        }
        const glideslope::gfx::Colour base = glideslope::gfx::cloud_base;
        const std::array<double, 3> to{static_cast<double>(base.r) * 255.0,
                                       static_cast<double>(base.g) * 255.0,
                                       static_cast<double>(base.b) * 255.0};
        std::vector<double> along;
        for (const std::size_t i : judged) {
            double apart = 0.0;
            double dot = 0.0;
            for (std::size_t c = 0; c < 3; ++c) {
                const double d = to[c] - dry.rgba[i * 4 + c];
                apart += d * d;
                dot += (frame.rgba[i * 4 + c] - dry.rgba[i * 4 + c]) * d;
            }
            if (apart >= 30.0 * 30.0) {
                along.push_back(dot / apart);
            }
        }
        if (along.size() * 2 < judged.size()) {
            fail("what is behind is the cloud base's colour over most of the frame's middle");
        }
        std::nth_element(along.begin(), along.begin() + static_cast<long>(along.size() / 2),
                         along.end());
        const double median = along[along.size() / 2];
        std::printf("a shaft: %.3f of the way from the dry frame to the cloud base's colour, "
                    "the median over %.2f%% of the frame's middle (%.3f to %.3f)\n",
                    median,
                    100.0 * static_cast<double>(along.size()) /
                        static_cast<double>(judged.size()),
                    alpha - 0.05, alpha + 0.05);
        if (std::abs(median - alpha) > 0.05) {
            fail("the frame does not show the rain shaft's alpha");
        }
    } else if (streaks) {
        const glideslope::gfx::Frame dry = load(argv[3]);
        if (dry.width != frame.width || dry.height != frame.height) {
            fail("the frames are not the same size");
        }
        const long least = std::stol(argv[4]);
        const auto lighter = [&](int x, int y) {
            const auto i = static_cast<std::size_t>(y * frame.width + x) * 4;
            int sum = 0;
            for (std::size_t c = 0; c < 3; ++c) {
                sum += frame.rgba[i + c] - dry.rgba[i + c];
            }
            return sum > 0;
        };
        long short_runs = 0;
        long runs = 0;
        for (int x = 0; x < frame.width; ++x) {
            int run = 0;
            for (int y = 0; y <= rows; ++y) {
                if (y < rows && lighter(x, y)) {
                    ++run;
                    continue;
                }
                if (run > 0) {
                    ++runs;
                    short_runs += run <= 2 ? 1 : 0;
                }
                run = 0;
            }
        }
        std::printf("streaks seen: %ld, %ld of them one or two pixels long (at least %ld)\n",
                    runs, short_runs, least);
        if (short_runs < least) {
            fail("the frame does not show rain falling far off");
        }
    } else if (silhouette) {
        const glideslope::gfx::Frame clear = load(argv[3]);
        if (clear.width != frame.width || clear.height != frame.height) {
            fail("the frames are not the same size");
        }
        char* end = nullptr;
        const double expected = std::strtod(argv[4], &end);
        if (end == argv[4] || *end != '\0' || !(expected > -90.0 && expected < 90.0)) {
            fail(std::string("not an angle in degrees: ") + argv[4], 2);
        }
        const double half = std::tan(glideslope::gfx::Camera{}.vertical_fov_rad / 2.0);
        std::vector<double> up;
        for (int x = frame.width * 9 / 20; x < frame.width * 11 / 20; ++x) {
            for (int y = 0; y < rows; ++y) {
                const auto i = static_cast<std::size_t>(y * frame.width + x);
                int apart = 0;
                for (std::size_t c = 0; c < 3; ++c) {
                    apart = std::max(apart, std::abs(frame.rgba[i * 4 + c] - clear.rgba[i * 4 + c]));
                }
                if (apart > 30) {
                    up.push_back(std::atan((1.0 - 2.0 * (y + 0.5) / frame.height) * half) * 180.0 /
                                 3.14159265358979323846);
                    break;
                }
            }
        }
        const auto columns = static_cast<std::size_t>(frame.width * 11 / 20 - frame.width * 9 / 20);
        if (up.size() != columns) {
            fail("no cloud in " + std::to_string(columns - up.size()) + " of the " +
                 std::to_string(columns) + " columns of the frame's middle");
        }
        std::nth_element(up.begin(), up.begin() + static_cast<long>(up.size() / 2), up.end());
        const double median = up[up.size() / 2];
        std::printf("the cloud's silhouette %.2f degrees up, the median over the middle "
                    "tenth's %zu columns (%.2f to %.2f)\n",
                    median, columns, expected - 1.0, expected + 1.0);
        if (std::abs(median - expected) > 1.0) {
            fail("the frame does not show the cloud's silhouette where its shape puts it");
        }
    } else if (between) {
        const glideslope::gfx::Frame from = load(argv[3]);
        const glideslope::gfx::Frame to = load(argv[4]);
        if (from.width != frame.width || from.height != frame.height ||
            to.width != frame.width || to.height != frame.height) {
            fail("the frames are not the same size");
        }
        std::vector<double> along;
        for (std::size_t i = 0; i < pixels; ++i) {
            double apart = 0.0;
            double dot = 0.0;
            for (std::size_t c = 0; c < 3; ++c) {
                const double d = to.rgba[i * 4 + c] - from.rgba[i * 4 + c];
                apart += d * d;
                dot += (frame.rgba[i * 4 + c] - from.rgba[i * 4 + c]) * d;
            }
            if (apart >= 30.0 * 30.0) {
                along.push_back(dot / apart);
            }
        }
        if (along.size() * 2 < pixels) {
            fail("the two skies are the same over most of the frame");
        }
        std::nth_element(along.begin(), along.begin() + static_cast<long>(along.size() / 2),
                         along.end());
        const double median = along[along.size() / 2];
        std::printf("between: %.3f of the way, the median over %.2f%% of the frame "
                    "(strictly between: 0.05 to 0.95)\n",
                    median, 100.0 * static_cast<double>(along.size()) /
                                static_cast<double>(pixels));
        if (median < 0.05 || median > 0.95) {
            fail("the frame is one sky, not between them");
        }
    } else {
        const glideslope::gfx::Frame dry = load(argv[3]);
        if (dry.width != frame.width || dry.height != frame.height) {
            fail("the frames are not the same size");
        }
        std::size_t differ = 0;
        std::size_t lighter = 0;
        for (std::size_t i = 0; i < pixels; ++i) {
            int most = 0;
            int sum = 0;
            for (std::size_t c = 0; c < 3; ++c) {
                const int d = frame.rgba[i * 4 + c] - dry.rgba[i * 4 + c];
                most = std::max(most, std::abs(d));
                sum += d;
            }
            if (most > 10) {
                ++differ;
                lighter += sum > 0 ? 1u : 0u;
            }
        }
        const double s = static_cast<double>(differ) / static_cast<double>(pixels);
        const double light =
            differ == 0 ? 0.0
                        : static_cast<double>(lighter) / static_cast<double>(differ);
        std::printf(
            "differing from the dry frame: %.2f%% of it (0.3%% to 30%%), %.0f%% of "
            "those lighter (over half)\n",
            100.0 * s, 100.0 * light);
        if (s < 0.003 || s > 0.3 || light <= 0.5) {
            fail("the frame does not show rain falling");
        }
    }
    return 0;
}
