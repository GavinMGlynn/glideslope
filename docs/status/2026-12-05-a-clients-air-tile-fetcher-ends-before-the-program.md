# A predicting client's air-tile fetcher ends before the program does

**What was asked.** Nightly 47448069037 (main at ded372ef, linux-debug ASan,
Ubuntu 24.04) failed two multi-process tests, each once in five repeats, on a
LeakSanitizer report: `a_client_flies_the_stations_around_it_the_nearers_weather_with_no_step_in_the_wind`
and `a_client_predicting_in_gusts_meets_each_at_the_servers_moment_within_the_steady_bound`.
904 bytes leaked from `ERR_set_mark` in OpenSSL's start-up, under
`curl_global_init` on a `world::TilesAhead` thread, with the rest of that
thread's OpenSSL state (its random generators, 240 bytes from
`CONF_modules_load`): 10,290 bytes in 52 allocations.

**What it was.** The leak was the client's, not the server's: `exits 1;0`
lists `glideslope_cli` first, and both programs' standard error is written
under "=== server" in the test's result. glideslope_cli kept the ground its
prediction flies over in a global, `connect_stovl_ground`, and with it the
air's tile fetcher and its thread. A global made before OpenSSL starts is
destroyed after OpenSSL's own `atexit` cleanup: on Ubuntu's OpenSSL 3.0.13,
`OPENSSL_cleanup` (`crypto/init.c`) calls `ossl_cleanup_thread`
(`crypto/initthread.c`), which deletes the thread-stop key while the fetcher's
thread is still alive. When that thread ends, joined by the global's
destructor, no thread-stop handler runs, and everything OpenSSL kept for it
leaks. It shows only when that thread fetched, which is a cold cache: the
first of a nightly's five repeats, where the downloads cache lacks the tiles
around Sydney's west.

**Rocky's OpenSSL does not do this.** Rocky 10's OpenSSL 3.5.8 runs no
`OPENSSL_cleanup` at exit: a breakpoint on it is never hit, and a probe that
initialises curl on a thread and joins it from a static destructor leaks
nothing here. Calling `OPENSSL_cleanup` from `atexit` right after
`curl_global_init` (where Ubuntu's OpenSSL registers it) makes the same probe
leak, and made the stations test, its air tiles removed from the cache, fail
here exactly as on CI (the same 904-byte stack), twice. With the fix below
the same emulated run passed. That emulation was a local probe only and is
not committed.

**What now works.**
- glideslope_cli lets go of `connect_stovl_ground` in `main`, before
  `end_process`, so its fetcher's thread is joined while the C runtime and
  OpenSSL are whole.
- It lets go of its copilot's seat there too (`connect_copilot.seat`, a
  global `PlayersCopilot`), found by #507's review: its ground is built on an
  async thread that fetches DEM tiles, and its model's request is another,
  either of which could be alive at exit - with `--take-back-while-looking`,
  an answer arriving after the take-back.
- `world::TilesAhead::alive()` and `frontend::PlayersCopilot::alive()` count
  those made and not yet destroyed, and `frontend::no_fetcher_left`
  (frontend/fetchers_left.hpp) is what the client, the server and the CLI
  end through: with any alive it says, a line for each kind, "N of the air's
  tile fetchers" or "N of the players' copilots still alive at the
  program's end", and ends 1 if it would have ended 0. So the order is
  checked on every platform, not only where OpenSSL leaks. Each one's
  destructor gives up its fetches and waits for its threads, so none alive
  means no such thread alive.
- `--test-keep-ground` keeps the global as it was kept before, for the
  test.

**Verification.**
- `a_predicting_client_ends_with_its_air_tile_fetcher_gone`
  (tests/cmake/client_ends_with_no_fetcher.cmake): two clients predicting
  over the ground, each case with its own server. As it is, the client exits 0 and
  says nothing; with `--test-keep-ground` it says one fetcher is
  alive and exits 1, every run, so the check is seen to fire. With the
  `reset()` line commented out the test failed ("the client did not end with
  its tile fetcher gone (exit 1)"), and passed again with it put back.
- The copilot's seat: `a_players_copilot_asked_on_the_players_machine_is_flown_by_the_server_as_recorded`
  failed with its `reset()` commented out ("1 of the players' copilots
  still alive", exit 1) and passed with it. No test of its own: that one,
  and every other test whose client has a copilot, now ends through the
  check, so a seat kept would fail them all.
- The two nightly tests and the new one, three times each here; the
  selftest hash unchanged (linux-debug 5b8493497b1073e2).

**Looked for elsewhere: other globals or statics owning a fetching thread.**
- `connect_stovl_ground` is the only global holding a `TilesAhead`; the
  server's is a member of `Fleet`, a local of `run`, and the window client's
  of its flight, a local too. Both now end through the same check.
- The window client's Cesium workers (`gfx::TerrainTiles`' `WorkerPool`)
  are joined when its terrain, a local, is destroyed (said in its comment).
- The CLI's copilot seat was a second global owning fetching threads (above),
  now let go of and counted. The window client's `PlayersCopilot` is a
  local of its run, counted the same. The server has none; its hand-over
  copilot (`copilot::Copilot`, a model request on a thread) belongs to its
  fleet's aircraft, a local of `run`, and is not counted: named here, not
  checked. The weather's `std::async` fetches are futures owned by local
  objects, whose destructors wait for them.
- Named and left: the server's `std::exit(1)` when it cannot write
  `--changed-file` ends with its fleet alive, an error exit already; and the
  CLI's `end_process(2)` on a bad `height` argument comes before any fetch.

**Searched.** "OpenSSL 3.0 LeakSanitizer ERR_set_mark
CONF_modules_load_file_ex leak thread OPENSSL_init_crypto curl_global_init",
"openssl issue ERR_STATE leaked thread exits after OPENSSL_cleanup atexit
thread-local key deleted" and "openssl 3.0 github issue thread local memory
leak init_thread_destructor": no upstream report of this. What I relied on
instead was OpenSSL 3.0.13's own source (crypto/init.c, crypto/initthread.c,
crypto/err/err.c at tag openssl-3.0.13) and its OPENSSL_init_crypto(3), which
says per-thread resources are freed at thread exit and that
`OPENSSL_thread_stop` is for threads that exit after their library context is
freed: https://docs.openssl.org/3.0/man3/OPENSSL_init_crypto/ . The leak is
this program's ordering, not OpenSSL's bug, so it is fixed in the code and
not suppressed.
