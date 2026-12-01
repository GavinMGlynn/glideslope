# Cesium Native's log names no key (2026-12-01)

Cesium Native logs a refused or failed tileset at error level with its URL -
"Received status code 429 for tileset https://tile.googleapis.com/v1/3dtiles/
root.json?key=..." - and a URL to Google carries the key it was asked with:
the user's own when they gave one, ion's when the tiles come through Cesium
ion. That line went to standard error, and from there into whatever kept it,
a CI log included.

Now every credential is withheld before anything is written:

- `platform::without_credentials` (src/platform/credentials.hpp) replaces the
  value of a URL query parameter named key, access_token, token, api_key,
  apikey or password, a bearer token, and an `Authorization:` or
  `X-Goog-Api-Key:` header's value with `(withheld)`, and changes nothing else.
- Cesium Native is given one logger wherever it takes one - the tileset's
  externals, the caching accessor, the SQLite cache - from `gfx::cesium_log()`
  (src/gfx/cesium_log.cpp): standard error, warnings and worse, through a sink
  that passes each line through `without_credentials` first. It is spdlog's
  default too once `log_to_standard_error()` has run, as the client does
  first thing; a tool that never calls it still hands Cesium Native this one,
  not spdlog's standard-output default.
- `HttpError`'s message is withheld the same way: it names the URL that
  failed, and the Cesium ion endpoint request carries `access_token=` in its.
- Google's Map Tiles API can be named by `GLIDESLOPE_GOOGLE_TILES_API`, held to
  the rule `GLIDESLOPE_CESIUM_ION_API` is (https, or http on the loopback, or
  it throws; both now share one function), so that a test can reach the
  user's-own-key way in through a stand-in.

Nothing in ext/ was changed.

## Verification

- `a_google_terrain_shot_refused_through_the_users_own_key_logs_no_key_on_<driver>`
  (new; tests/cmake/google_quota_refused.cmake with `WAY=key`): the client,
  given the fake key `fake-google-key-for-the-log-test` and the stand-in as
  Google's API, is refused with Google's 429. Its standard error must show the
  refused URL logged as `root.json?key=(withheld)` - so the log was there to
  read - and carry the key nowhere.
- `a_google_terrain_shot_refused_for_quota_draws_no_frame_and_says_so_on_<driver>`
  holds the ion way in to the same: a fake ion token, and the key ion's
  answer named withheld from the log.
- Every client test's standard error is judged by `glideslope_judge_leaks`
  (tests/cmake/client.cmake), which now calls `glideslope_judge_credentials`:
  any key or token query parameter whose value is not `(withheld)`, or the
  `GLIDESLOPE_GOOGLE_MAPS_KEY` or `GLIDESLOPE_CESIUM_ION_TOKEN` the run was
  given (eight characters or more), fails the test without repeating it. The
  client (`glideslope`) is the only executable that loads Google tiles;
  `glideslope_cli` and the server load none.
- Unit tests: `a_key_or_token_in_a_url_or_header_is_withheld_from_what_reports_it`
  walks all 24 spellings (six names, two cases, first in the query and after
  another parameter), the two headers, a bearer token, text that only looks
  like one, and an `HttpError`; `a_google_tiles_api_that_would_send_the_key_in_the_clear_is_refused`
  walks the ten names the ion one does.

## Seen red

With the sink's withholding taken out (each line passed to standard error as
Cesium Native gave it), both Google refusal tests failed on vulkan, linux-debug:
"FAIL: the run's standard error carries a credential, after ?key= - it is not
repeated here". With `without_credentials` returning its text unchanged, the
unit test failed: "key after ? is withheld: ... root.json?key=AIzaFAKE-...".
Both reverted, and all green again.

The judge then found a leak of the client's own: the two ion stand-in tests
(`a_terrain_ion_run_whose_tiles_never_arrive_*`) failed on
`?key=stand-in` - the Bing metadata URL the stand-in names - because
gfx/fetches.cpp printed a failed request's URL itself before HttpError's
already-withheld message. It now prints the message alone, and the refused
non-GET line withholds too. Those two tests had hung to their timeout on
that failure rather than failing, since the judge stopped their inner half
before it stopped the stand-in; ion_stalled.cmake now makes a credential a
verdict first, as google_quota_refused.cmake does.

## From the review of #467

- The judge read past a withheld value: `?key=(withheld): Timeout was
  reached`, what fetches.cpp now prints, was called a credential, and a `;`
  in the text split CMake's list of matches. It now takes a value as
  "(withheld)" or what a key is made of, case aside, after ?, &, #, `&amp;`,
  or percent-escaped. `a_run_is_said_to_carry_a_credential_only_when_one_is_not_withheld`
  (tests/cmake/credentials_judged.cmake) walks 17 lines - 7 carrying none,
  that line among them, 9 carrying one, and the run's own key. Seen red
  against the first judge: that line called a credential, and six that carry
  one (`Key=`, `ACCESS_TOKEN=`, `#token=`, `&amp;key=`, two escaped) not.
- `GLIDESLOPE_CESIUM_ION_API` and `GLIDESLOPE_GOOGLE_TILES_API` took
  `http://127.0.0.1:80@evil.example` and `http://localhost:x@evil.example` as
  the loopback. An `@` anywhere in the authority is now refused, and a
  loopback's port must be digits; both are on the refused list (12 names
  walked; `http://localhost:x` and `http://127.0.0.1:9x` test the port
  check alone, 14 walked). Seen red: "http://127.0.0.1:80@evil.example is
  refused"; and with the digit check taken out, "http://localhost:x is
  refused".
- The redactor also withholds after `#` and `;` (`&amp;key=`), when escaped
  (`%3Fkey%3D`, `%26key%3D`, `%23key%3D`), and a `Proxy-Authorization:`
  header's value;
  the unit test walks 48 plain spellings (six names, two cases, four places),
  four escaped ones and the header. Seen red: "key after # is withheld".
