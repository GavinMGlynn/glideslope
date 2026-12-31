# The redirect test comes back to pull requests (2027-01-01)

Phase 12a: "The HTTPS redirect test comes back to pull requests", by its
second way out: it now fetches its redirect from a host that does not
throttle CI's runners - two servers of its own, on the loopback address.

It had fetched the licence through github.com's redirect to its raw host.
github.com answered CI's macOS runners 429 Too Many Requests, twice on
2026-12-25 (run 51636671805 and its rerun), so it moved nightly only; and
it failed with 429 again on main's macOS debug and the nightly every day
since, last on main's push run 52985061308 (2026-12-31). The runner's
address was throttled, not the client's redirect.

## What now works

- **`a_get_follows_every_kind_of_redirect_to_the_file_and_reads_its_headers`**
  (tests/unit/test_http.cpp), on every pull request again, with
  `OneRequestServer`, the loopback server the POST tests use:
  - one server answers each of 301, 302, 303, 307 and 308 with a Location
    on a second server, which serves a 3,000-byte file of every byte value;
  - and two redirects in a row, 302 then 307, across three servers;
  - each fetch must end 200 with the file byte for byte, the file's
    headers and none of a redirect's (its Location), and each server
    asked for the path the one before pointed at.
- The test is off tests/cmake/nightly_tests.cmake (8 entries, from 9), and
  renamed: it no longer goes through HTTPS. The cost tables carry the new
  name.

## Verification

It passes on Linux debug (libcurl), in 0.04 s, and on Windows release
(WinHTTP), built by tools/windows_build.sh. macOS (NSURLSession) is run only
by CI's macOS jobs, on this pull request's full run. Seen failing on deliberate
bugs in src/platform/http_curl.cpp, each then reverted:

| Bug | Failure |
|---|---|
| A GET follows no redirect | a 301: status 200 after the redirect, not 301 |
| Each response's headers kept, not cleared at a status line | a 301: none of the redirect's headers kept, its Location among them |
| At most one redirect followed | two redirects in a row: Maximum (1) redirects followed |


## Not shown

- **No redirect over TLS, nor to another host name**: the servers speak
  plain HTTP on 127.0.0.1, on different ports. HTTPS itself is still
  fetched by `an_https_get_fetches_a_pinned_file_byte_for_byte`, from
  Copernicus's S3, which has not throttled CI.
- **Ten redirects in a row, and an eleventh refused**, are not walked.
