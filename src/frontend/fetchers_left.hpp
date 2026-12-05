#pragma once

// **No fetcher outlives the program** (CI nightly 47448069037): what every
// program's main ends with. A thread fetching over HTTPS that is still alive
// at exit() is alive when the TLS library tears itself down: OpenSSL 3.0's
// atexit cleanup on Ubuntu 24.04 deletes its thread-stop key under it, and
// everything OpenSSL kept for that thread leaks. Rocky's OpenSSL 3.5.8 runs
// no such cleanup, so this says it everywhere, not only where it leaks.

namespace glideslope::frontend {

// Given the code a program would end with: with no world::TilesAhead and no
// PlayersCopilot alive (each one's `alive()`, each owning threads that fetch),
// `code`; with any, a line for each kind on the error stream, as `program`,
// and 1 if it would have ended 0.
int no_fetcher_left(int code, const char* program);

} // namespace glideslope::frontend
