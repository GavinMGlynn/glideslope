#include "frontend/fetchers_left.hpp"

#include "frontend/players_copilot.hpp"
#include "world/download.hpp"

#include <cstdio>

namespace glideslope::frontend {

int no_fetcher_left(int code, const char* program) {
    const int tiles = world::TilesAhead::alive();
    const int copilots = PlayersCopilot::alive();
    if (tiles > 0) {
        std::fprintf(stderr,
                     "%s: %d of the air's tile fetchers still alive at the program's end: "
                     "each must be let go of before it ends\n",
                     program, tiles);
    }
    if (copilots > 0) {
        std::fprintf(stderr,
                     "%s: %d of the players' copilots still alive at the program's end: "
                     "each must be let go of before it ends\n",
                     program, copilots);
    }
    if (tiles == 0 && copilots == 0) {
        return code;
    }
    return code == 0 ? 1 : code;
}

} // namespace glideslope::frontend
