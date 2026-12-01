#include "harness.hpp"

#include "platform/paths.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using glideslope::platform::read_default_server;
using glideslope::test::check;

namespace {

const char* a_key() {
    return "49cf887bbb3a100176a197ad23dd9ddf835f42a985cd7e3bebc5421b8305fb75";
}

} // namespace

// **A `server.txt` names a host, a port and a key**, in that order, on one
// line. That is what `--online` reads and all a client needs: the key in it is
// the half a server prints at startup, so the file may be passed around.
GLIDESLOPE_TEST(a_server_txt_names_a_host_a_port_and_a_key) {
    const std::string line = std::string("glideslope.example.org 47801 ") + a_key();
    const auto got = read_default_server(line);
    check(got.has_value(), "a plain line is read");
    check(got->host == "glideslope.example.org", "the host is kept");
    check(got->port == 47801, "and the port, not " + std::to_string(got->port));
    check(got->key_hex == a_key(), "and the key");

    // A trailing newline, a carriage return, and leading comment lines: all
    // things a file that was e-mailed or checked in will have.
    const auto crlf = read_default_server(line + "\r\n");
    check(crlf.has_value() && crlf->port == 47801, "a CRLF line ending is read");
    const auto commented = read_default_server(
        std::string("# the club's server, from Gavin\n\n") + line + "\n");
    check(commented.has_value() && commented->host == "glideslope.example.org",
          "comments and blank lines are skipped");

    // The first line that is one wins, so a file may keep old servers below.
    const auto first = read_default_server(
        line + "\nother.example.org 47802 " + a_key() + "\n");
    check(first.has_value() && first->host == "glideslope.example.org",
          "the first line that is a server is the one used");

    // An upper-case key is read, because somebody will paste one.
    std::string shouted = a_key();
    for (char& c : shouted) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    check(read_default_server("h 1 " + shouted).has_value(),
          "an upper-case key is still a key");
}

// **Every way a line can fail to be one is refused**, walked and counted, so
// a `--online` that found a file would never connect somewhere it was not
// told to.
GLIDESLOPE_TEST(anything_that_is_not_a_server_line_is_refused) {
    const std::string key = a_key();
    const std::vector<std::pair<std::string, std::string>> wrong = {
        {"nothing at all", ""},
        {"only a host", "host\n"},
        {"a host and a port", "host 47801\n"},
        {"a fourth word", "host 47801 " + key + " extra\n"},
        {"a port that is not a number", "host forty " + key + "\n"},
        {"a port of nought", "host 0 " + key + "\n"},
        {"a port past 65535", "host 70000 " + key + "\n"},
        {"a negative port", "host -1 " + key + "\n"},
        {"a key that is too short", "host 47801 " + key.substr(0, 63) + "\n"},
        {"a key that is too long", "host 47801 " + key + "a\n"},
        {"a key that is not hexadecimal", "host 47801 " + key.substr(0, 63) + "z\n"},
        {"only comments", "# a comment\n# another\n"},
        {"only blank lines", "\n\n   \n"},
    };
    std::size_t refused = 0;
    for (const auto& [what, text] : wrong) {
        check(!read_default_server(text).has_value(),
              std::string("a file with ") + what + " names no server");
        ++refused;
    }
    check(refused == wrong.size(), "every way was walked");
    check(refused == 13, "thirteen ways, and the list above holds thirteen");

    // And a file whose good line comes after a bad one still works: a broken
    // line is skipped, not fatal.
    check(read_default_server("host 0 " + key + "\nhost 47801 " + key + "\n")
              .has_value(),
          "a line that is not one does not spoil the file");
}

namespace {

// Sets or clears an environment variable, on every platform.
void set_environment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str()); // an empty value removes it
#else
    if (value.empty()) {
        unsetenv(name);
    } else {
        setenv(name, value.c_str(), 1);
    }
#endif
}

} // namespace

namespace {

// Names five places `where` is to take from `variable`, and nine it is to
// refuse, and that unset it is `fallback`.
void walk_keyed_service(const char* variable, std::string (*where)(),
                        const std::string& fallback) {
    // Each test is a process of its own, so what this sets goes with it.
    set_environment(variable, "");
    check(where() == fallback, std::string("unset, it is ") + fallback);

    const std::vector<std::pair<std::string, std::string>> taken{
        {"https://ion.example.org/", "https://ion.example.org"},
        {"http://127.0.0.1:4711", "http://127.0.0.1:4711"},
        {"http://127.0.0.1/", "http://127.0.0.1"},
        {"http://localhost:8080/", "http://localhost:8080"},
        {"http://[::1]:9", "http://[::1]:9"},
    };
    const std::vector<std::string> refused{
        "http://api.cesium.com",
        "http://127.0.0.1.example.org",
        "http://localhost.example.org:80",
        "ftp://127.0.0.1",
        "api.cesium.com",
        // The loopback as a user name and password, and somewhere else the host.
        "http://127.0.0.1:80@evil.example",
        "http://localhost:x@evil.example",
        // A loopback's port is digits, or it is not a port.
        "http://localhost:x",
        "http://127.0.0.1:9x",
    };
    std::size_t walked = 0;
    for (const auto& [named, is] : taken) {
        set_environment(variable, named);
        check(where() == is, named + " is taken, as " + is);
        ++walked;
    }
    for (const std::string& named : refused) {
        set_environment(variable, named);
        bool threw = false;
        try {
            (void)where();
        } catch (const std::runtime_error&) {
            threw = true;
        }
        check(threw, named + " is refused");
        ++walked;
    }
    set_environment(variable, "");
    check(walked == taken.size() + refused.size() && walked == 14,
          "fourteen names walked, five taken and nine refused");
}

} // namespace

// **The user's token goes wherever GLIDESLOPE_CESIUM_ION_API names**, in the
// query of each request, so only https - or http no further than this machine -
// may be named. A host that merely begins like the loopback is not it.
GLIDESLOPE_TEST(a_cesium_ion_api_that_would_send_the_token_in_the_clear_is_refused) {
    walk_keyed_service("GLIDESLOPE_CESIUM_ION_API", glideslope::platform::cesium_ion_api,
                       "https://api.cesium.com");
}

// **The user's Google key goes wherever GLIDESLOPE_GOOGLE_TILES_API names**,
// the same way, and is held to the same rule.
GLIDESLOPE_TEST(a_google_tiles_api_that_would_send_the_key_in_the_clear_is_refused) {
    walk_keyed_service("GLIDESLOPE_GOOGLE_TILES_API", glideslope::platform::google_tiles_api,
                       "https://tile.googleapis.com");
}
