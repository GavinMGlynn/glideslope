#pragma once

// What a credential looks like in text, so that it can be kept out of it.

#include <string>
#include <string_view>

namespace glideslope::platform {

// What a withheld credential is written as.
inline constexpr std::string_view withheld = "(withheld)";

// `text` with every credential it carries replaced by `withheld`:
//
// - the value of a URL's query parameter named key, access_token, token,
//   api_key, apikey or password (case aside) - a Google Maps Platform key
//   rides in `key`, and a Cesium ion token in `access_token` - after ?, &, #
//   or ; (`&amp;key=`), or percent-escaped (`%3Fkey%3D`, `%26key%3D`, `%23key%3D`);
// - what follows `Bearer `;
// - the value of an `Authorization:`, `Proxy-Authorization:` or
//   `X-Goog-Api-Key:` header, to the end of its line.
//
// **Why**: a URL is what a failed request is reported by, and a URL to Google
// or to Cesium ion carries the user's own key in it. Whatever is logged or
// thrown with a URL in it passes through this first (platform/http.hpp's
// HttpError, gfx's log of Cesium Native), so that the key is never in the
// output - nor in whatever kept it, a CI log included.
//
// Everything else is as it was: the host and path still say which request
// it was.
std::string without_credentials(std::string_view text);

} // namespace glideslope::platform
