# A cold start's DEM fetched over kept connections (2027-01-01)

Phase 15's "A cold start fetches the DEM's blocks one at a time" (found
2026-12-05). A cold shot's ranged reads of the DEM each opened a connection
of their own to the bucket in Frankfurt: TCP's handshake, TLS's and slow
start, every time. That was 2.7 s a range then. Now every request to a host
goes over the connection the last one left open.

## What now works

- **Linux, libcurl** (`platform/http_curl.cpp`):
  - Every request shares one curl share handle for the process: its
    connections, DNS and TLS sessions, each kind of data under a lock of
    its own.
  - A libcurl without sharing, or without sharing connections (before
    7.57), shares what it can, or nothing, and connects as before.
- **Windows, WinHTTP** (`platform/http_winhttp.cpp`):
  - One session is kept for the process, one for each user agent. WinHTTP
    keeps a session's connections between its requests.
  - Each request's timeouts are now set on its own handle rather than the
    session's. gzip's decompression is set once, on the session.
- **macOS, NSURLSession** (`platform/http_nsurlsession.mm`): the two
  sessions are kept for the process, a GET's that follows redirects and a
  POST's that follows none. Each request still carries its own timeout, and
  no session is invalidated after a request. This one is compiled by CI's
  macOS jobs alone.
- The terrain still reads the DEM one range at a time, behind its reader's
  lock. Fetching in parallel was not needed for the verification, and was
  not done.

## Verification

- **The cold wait's DEM figure, more than halved over three runs and a
  fourth**:
  - The c172p at Sydney, linux-release, on this WSL machine:
    `glideslope --headless --gpu-driver vulkan --size 480x300 --shot ..
    --view cockpit --shot-at 1200`, as on 2026-12-05.
  - Cold means a scratch `GLIDESLOPE_CACHE` holding only the geoid's zip
    and the runways, with `GLIDESLOPE_BUILDINGS=off`.
  - The figures are the shot's own "the DEM's files fetched in".

  | build | DEM fetched | the shot's whole wait |
  | --- | --- | --- |
  | main (52b391ae) | 31.8 s | 38.6 s |
  | main | 28.0 s | 33.1 s |
  | main | 31.2 s | 35.0 s |
  | kept connections | 13.4 s | 18.1 s |
  | kept connections | 12.7 s | 16.8 s |
  | kept connections | 12.9 s | 16.5 s |
  | main, again after them | 31.2 s | 36.1 s |
  | kept connections, again | 10.1 s | 15.9 s |

  The mean of main's four is 30.6 s; of kept connections' four, 12.3 s,
  40% of it. Main's figures are lower than 2026-12-05's 43 s: the network
  to Frankfurt differs from day to day, which is why the runs are
  interleaved here.
- `every_get_after_the_first_to_a_host_goes_over_the_connection_the_first_left_open`:
  - A loopback server keeps its connections, serving each on its own
    thread, and counts them.
  - It is asked ten GETs, five from one thread and then five from another.
  - All ten are answered over one connection.
  - Deliberate bug: with the share left off the request, all ten took a
    connection each, and the test failed ("not 10"). Reverted.
  - On Windows it holds WinHTTP's kept session. On macOS, CI's macOS jobs
    run it on NSURLSession's.
- Every other HTTP, download and ranged-read test passes on the kept
  connections (59 locally). Those servers close after one request, and a
  closed connection is left for a new one.

## Not shown

- The terrain's DEM reads are still one at a time. Reads in parallel would
  take off more, but the DEM reader's lock, and the buildings' share of
  it, are unchanged.
- The macOS change was compiled by nobody before CI.
