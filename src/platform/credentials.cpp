#include "platform/credentials.hpp"

#include <array>
#include <cstddef>

namespace glideslope::platform {

namespace {

char lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

// Whether `text` holds `word` at `at`, case aside. `word` is in lower case.
bool holds_at(std::string_view text, std::size_t at, std::string_view word) {
    if (at + word.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < word.size(); ++i) {
        if (lower(text[at + i]) != word[i]) {
            return false;
        }
    }
    return true;
}

// What a key, a token or a percent-escaped value is made of: a Google key
// is letters, digits, - and _; a Cesium ion token is a JWT, whose parts are
// joined by dots; a bearer token may be base64, with + / and =.
bool in_value(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '_' || c == '.' || c == '~' || c == '%' || c == '+' ||
           c == '/' || c == '=';
}

// A query parameter's name: after ?, &, # or ; (the last for `&amp;`, a URL
// written into HTML or XML), and then =; or after a percent-escaped ? or &
// (%3F, %26), and then a percent-escaped = (%3D) - a URL carried inside
// another's query.
constexpr std::array<std::string_view, 6> parameters = {
    "key", "access_token", "token", "api_key", "apikey", "password"};

// Withheld to the end of the line.
constexpr std::array<std::string_view, 3> headers = {
    "authorization:", "proxy-authorization:", "x-goog-api-key:"};

// The length of the parameter that starts at `at` - its name, and the = or
// %3D after it, with the %3F, %26 or %23 before it if `escaped` - or 0 if
// none does.
std::size_t parameter_at(std::string_view text, std::size_t at, bool escaped) {
    if (escaped && !holds_at(text, at, "%3f") && !holds_at(text, at, "%26") &&
        !holds_at(text, at, "%23")) {
        return 0;
    }
    const std::size_t from = escaped ? at + 3 : at;
    const std::string_view equals = escaped ? "%3d" : "=";
    for (const std::string_view p : parameters) {
        if (holds_at(text, from, p) && holds_at(text, from + p.size(), equals)) {
            return from + p.size() + equals.size() - at;
        }
    }
    return 0;
}

// Where the value that starts at `from` ends: at the first character no key
// is made of, or at the next parameter - &, or a percent-escaped & or #.
std::size_t value_end(std::string_view text, std::size_t from) {
    std::size_t end = from;
    while (end < text.size() && text[end] != '&' && in_value(text[end]) &&
           !holds_at(text, end, "%26") && !holds_at(text, end, "%23")) {
        ++end;
    }
    return end;
}

constexpr std::string_view bearer = "bearer ";

} // namespace

std::string without_credentials(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    // Copies what starts the credential, and withholds what follows it up to
    // `end`, if anything does.
    const auto withhold = [&](std::size_t at, std::size_t said, std::size_t end) {
        out.append(text.substr(at, said));
        if (end > at + said) {
            out.append(withheld);
        }
    };
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t next = i;
        std::size_t parameter = 0;
        if (i > 0 && (text[i - 1] == '?' || text[i - 1] == '&' || text[i - 1] == '#' ||
                      text[i - 1] == ';')) {
            parameter = parameter_at(text, i, false);
        }
        if (parameter == 0) {
            parameter = parameter_at(text, i, true);
        }
        if (parameter > 0) {
            const std::size_t end = value_end(text, i + parameter);
            withhold(i, parameter, end);
            next = end;
        }
        if (next == i && (i == 0 || !in_value(text[i - 1]))) {
            for (const std::string_view h : headers) {
                if (holds_at(text, i, h)) {
                    std::size_t said = h.size();
                    while (i + said < text.size() && text[i + said] == ' ') {
                        ++said;
                    }
                    std::size_t end = i + said;
                    while (end < text.size() && text[end] != '\n' &&
                           text[end] != '\r') {
                        ++end;
                    }
                    withhold(i, said, end);
                    next = end;
                    break;
                }
            }
            if (next == i && holds_at(text, i, bearer)) {
                std::size_t end = i + bearer.size();
                while (end < text.size() && in_value(text[end])) {
                    ++end;
                }
                withhold(i, bearer.size(), end);
                next = end;
            }
        }
        if (next == i) {
            out.push_back(text[i]);
            next = i + 1;
        }
        i = next;
    }
    return out;
}

} // namespace glideslope::platform
