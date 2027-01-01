# A cold start's DEM fetched over kept connections (2027-01-01)

Phase 15's "A cold start fetches the DEM's blocks one at a time" (found
2026-12-05). A cold shot's ranged reads of the DEM each opened a connection
of their own to the bucket in Frankfurt: TCP's handshake, TLS's and slow
start, every time. That was 2.7 s a range then. Now every request to a host
goes over the connection the last one left open.

## What now works

- **Linux, libcurl** (`platform/http_curl.cpp`):
  - Easy handles are kept for the next request, by the host each last
    asked, and lent one request at a time. A handle keeps the connections
    its requests left open.
  - So a request after another to the same host goes over the connection
    the last one left, whichever thread asks. No handle is ever used by two
    threads at once, which libcurl supports.
  - At most eight are kept for a host. Where libcurl has no
    `curl_easy_reset`, nothing is kept.
  - DNS and TLS sessions are shared by every handle, through one share
    handle under locks, which libcurl supports across threads.
  - Connections are not shared. libcurl does not support one pool of
    connections for threads asking at once (CURLSHOPT_SHARE,
    CURL_LOCK_DATA_CONNECT), and Cesium Native's workers do ask at once.
  - The first version shared them, and the review found it.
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

- **The cold wait's DEM figure, more than halved on the mean of six
  interleaved pairs**:
  - The c172p at Sydney, linux-release, on this WSL machine:
    `glideslope --headless --gpu-driver vulkan --size 480x300 --shot ..
    --view cockpit --shot-at 1200`, as on 2026-12-05.
  - Cold means a scratch `GLIDESLOPE_CACHE` holding only the geoid's zip
    and the runways, with `GLIDESLOPE_BUILDINGS=off`.
  - The figures are the shot's own "the DEM's files fetched in".

  Six pairs, interleaved, main (52b391ae) then this branch:

  | pair | main: DEM fetched | handles kept by host: DEM fetched | whole wait, main and kept |
  | --- | --- | --- | --- |
  | 1 | 28.5 s | 7.7 s | 33.0 s, 9.9 s |
  | 2 | 30.2 s | 29.8 s | 34.9 s, 31.9 s |
  | 3 | 30.7 s | 4.1 s | 35.2 s, 7.4 s |
  | 4 | 35.4 s | 4.4 s | 40.2 s, 7.8 s |
  | 5 | 31.4 s | 16.1 s | 35.3 s, 19.1 s |
  | 6 | 37.9 s | 19.0 s | 42.4 s, 20.5 s |

  - The means are 32.4 s and 13.5 s, 42%. The medians are 31.1 s and
    11.9 s.
  - The kept handles vary widely, 4.1 to 29.8 s, and one pair barely
    differs. Why the pool sometimes reads the DEM nearly as slowly as a
    fresh connection each time is not known.
  - Main's figures are lower than 2026-12-05's 43 s: the network to
    Frankfurt differs from day to day, which is why the runs are
    interleaved.
  - **What was tried first:**
    - One share handle pooling connections for every thread: a mean of
      12.3 s over four runs, but unsupported by libcurl across threads.
    - A handle kept on each thread: 21.6 to 25.3 s, since the terrain's
      eight workers each opened their own.
    - One pool for every host: 14.0 to 21.4 s, since the DEM's reads were
      lent handles whose connections were to the imagery's host.
- `every_get_after_another_goes_over_the_connection_it_left_and_threads_at_once_are_each_answered`:
  - A loopback server keeps its connections, serving each on its own
    thread, and counts them.
  - Ten GETs, five from one thread and then five from another, are
    answered over one connection.
  - Forty more, ten from each of four threads at once, are each answered
    with the body asked, over four connections at most.
  - Run in the sanitized build.
  - Deliberate bug: with no handle kept, all fifty took a connection each,
    and the test failed ("not 10"). Reverted.
  - On Windows it holds WinHTTP's kept session to the same figures.
  - **On macOS connections are kept, but not always**: NSURLSession says a
    request is complete before its connection may be lent again, so one that
    follows at once may open another. Ten went over three and all fifty over
    seven on CI (run 53130361580, the test's first there, which it failed).
    There it is held to half as many connections as GETs: 5 of 10, 25 of 50.
- Every other HTTP, download and ranged-read test passes on the kept
  connections (59 locally). Those servers close after one request, and a
  closed connection is left for a new one.

## Not shown

- **Windows' and macOS's speed-up is not measured**: the figures above are
  Linux's. Windows runs the test on WinHTTP's kept session; macOS's is
  compiled and run by CI alone.

- The terrain's DEM reads are still one at a time. Reads in parallel would
  take off more, but the DEM reader's lock, and the buildings' share of
  it, are unchanged.
- The macOS change was compiled by nobody before CI.
