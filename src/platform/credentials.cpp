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

// After ? or &.
constexpr std::array<std::string_view, 6> parameters = {
    "key=", "access_token=", "token=", "api_key=", "apikey=", "password="};

// Withheld to the end of the line.
constexpr std::array<std::string_view, 2> headers = {"authorization:",
                                                     "x-goog-api-key:"};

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
        if (i > 0 && (text[i - 1] == '?' || text[i - 1] == '&')) {
            for (const std::string_view p : parameters) {
                if (holds_at(text, i, p)) {
                    std::size_t end = i + p.size();
                    while (end < text.size() && text[end] != '&' &&
                           in_value(text[end])) {
                        ++end;
                    }
                    withhold(i, p.size(), end);
                    next = end;
                    break;
                }
            }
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
