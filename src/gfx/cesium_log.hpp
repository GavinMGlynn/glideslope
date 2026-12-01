#pragma once

// The log Cesium Native writes to.

#include <memory>

namespace spdlog {
class logger;
}

namespace glideslope::gfx {

// Puts Cesium Native's log on standard error.
//
// Cesium Native logs through spdlog, whose default logger writes to standard
// *output* - the stream the client's own output goes to. A log line then
// lands in the middle of one of ours: a `--trace` line has been cut in half
// by "[error] [SqliteCache.cpp] database is locked", which happens when tests
// run at once and share one cache, and the test reading that line saw half a
// number. Standard output is what the program says; standard error is what
// goes wrong with it, and that is where this puts the log.
//
// It is cesium_log() below: warnings and worse, every credential withheld.
//
// Call it before anything that can log - the client does, first thing. It may
// be called more than once.
void log_to_standard_error();

// The log Cesium Native is given, wherever it is given one: standard error,
// warnings and worse, and every credential withheld from each line
// (platform/credentials.hpp). Cesium Native names the URL of a tile or
// tileset that failed, and a URL to Google carries the key it was asked with
// - the user's own, on that way in - and one to Cesium ion its token. Without
// this they would be in whatever kept the output, a CI log included.
std::shared_ptr<spdlog::logger> cesium_log();

} // namespace glideslope::gfx
