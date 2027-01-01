#include "harness.hpp"

#include "platform/http.hpp"
#include "platform/paths.hpp"
#include "world/digest.hpp"
#include "world/json.hpp"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef __linux__
#include <csignal>
#endif

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using glideslope::platform::http_get;
using glideslope::platform::http_post;
using glideslope::platform::HttpError;
using glideslope::platform::HttpRequest;
using glideslope::platform::HttpResponse;
using glideslope::test::check;
using glideslope::test::fail;

namespace {

// The first request of a test: without the network the test cannot run, and is
// skipped - unless the network is required, as in CI.
HttpResponse first_get(const HttpRequest& request) {
    try {
        return http_get(request);
    } catch (const HttpError& e) {
        if (!glideslope::test::network_required()) {
            glideslope::test::skip(std::string("no network here: ") + e.what());
        }
        throw;
    }
}

HttpRequest get(const std::string& url) {
    HttpRequest r;
    r.url = url;
    return r;
}

} // namespace

GLIDESLOPE_TEST(an_https_get_fetches_a_pinned_file_byte_for_byte) {
    const HttpResponse r =
        first_get(get("https://copernicus-dem-30m.s3.amazonaws.com/tileList.txt"));
    std::printf("fetched through %s\n", glideslope::platform::http_client().c_str());
    check(r.status == 200, "status 200, not " + std::to_string(r.status));
    check(r.body.size() == 1110900,
          "1110900 bytes, not " + std::to_string(r.body.size()));
    check(glideslope::world::sha256_hex(r.body) ==
              "10604e3052c98a09e9216f1a8f0a555a04148419757575f783d4937fd44316dc",
          "the pinned SHA-256");
    check(r.headers.count("content-length") == 1 &&
              r.headers.at("content-length") == "1110900",
          "headers are read, with lower-case names");
    // S3's ETag for a file uploaded whole is its MD5 - what a DEM download is
    // checked against.
    check(r.headers.count("etag") == 1 &&
              r.headers.at("etag") == "\"" + glideslope::world::md5_hex(r.body) + "\"",
          "the ETag is the body's MD5");
}

GLIDESLOPE_TEST(an_http_error_status_is_a_response_and_a_failed_request_is_an_error) {
    const HttpResponse missing =
        first_get(get("https://copernicus-dem-30m.s3.amazonaws.com/no-such-file-here"));
    check(missing.status == 404,
          "a missing file is status 404, not " + std::to_string(missing.status));

    HttpRequest limited = get("https://copernicus-dem-30m.s3.amazonaws.com/tileList.txt");
    limited.max_body = 1000;
    try {
        http_get(limited);
        fail("a body over its limit was accepted");
    } catch (const HttpError& e) {
        check(std::string(e.what()).find("more than 1000 bytes") != std::string::npos,
              std::string("refused for its size, not: ") + e.what());
    }

    try {
        http_get(get("https://glideslope-no-such-host.invalid/"));
        fail("a host that cannot exist answered");
    } catch (const HttpError&) {
    }
}

GLIDESLOPE_TEST(a_download_cannot_be_killed_by_a_server_hanging_up) {
#ifdef __linux__
    // libcurl's requests are made with CURLOPT_NOSIGNAL, so it leaves SIGPIPE
    // - raised by TLS writing to a connection the server has closed - to the
    // program. Once downloading, the program ignores it.
    try {
        http_get(get("https://glideslope-no-such-host.invalid/"));
    } catch (const HttpError&) {
    }
    struct sigaction now{};
    sigaction(SIGPIPE, nullptr, &now);
    check(now.sa_handler == SIG_IGN, "SIGPIPE is ignored once downloads are made");
#else
    glideslope::test::skip("SIGPIPE is libcurl's on Linux; elsewhere the system's "
                           "HTTP does not raise it");
#endif
}

namespace {

#ifdef _WIN32
using Socket = SOCKET;
using Length = int; // what Winsock's send and recv count in
constexpr Socket no_socket = INVALID_SOCKET;
void close_socket(Socket s) {
    ::closesocket(s);
}
#else
using Socket = int;
using Length = std::size_t;
constexpr Socket no_socket = -1;
void close_socket(Socket s) {
    ::close(s);
}
#endif

// **A server for one request**, on the loopback address: it keeps every byte
// of the request it is sent and answers it with `answer`, then closes. What
// the client sent can be checked byte for byte, and nothing leaves the
// machine. The answer may instead be made from the request's head, as a
// server choosing an encoding from Accept-Encoding makes it.
class OneRequestServer {
public:
    using Answer = std::function<std::string(const std::string& head)>;
    explicit OneRequestServer(std::string answer)
        : OneRequestServer(Answer([answer](const std::string&) { return answer; })) {}
    explicit OneRequestServer(Answer answer) : answer_(std::move(answer)) {
#ifdef _WIN32
        WSADATA data;
        ::WSAStartup(MAKEWORD(2, 2), &data);
#endif
        listening_ = ::socket(AF_INET, SOCK_STREAM, 0);
        check(listening_ != no_socket, "a socket to listen on");
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        at.sin_port = 0;
        check(::bind(listening_, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0 &&
                  ::listen(listening_, 1) == 0,
              "listening on the loopback address");
        socklen_t size = sizeof at;
        ::getsockname(listening_, reinterpret_cast<sockaddr*>(&at), &size);
        port_ = ntohs(at.sin_port);
        thread_ = std::thread([this] { serve(); });
    }
    ~OneRequestServer() {
        // A server never asked is still waiting to accept: shut down, the
        // wait ends, where closing alone would not end it on Linux.
#ifndef _WIN32
        ::shutdown(listening_, SHUT_RDWR);
#endif
        close_socket(listening_);
        thread_.join();
    }
    bool asked() const {
        return !head_.empty();
    }
    OneRequestServer(const OneRequestServer&) = delete;
    OneRequestServer& operator=(const OneRequestServer&) = delete;

    std::string url(const std::string& path) const {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }
    // The request as it arrived: its head, and its body.
    std::string head() const {
        return head_;
    }
    std::string body() const {
        return body_;
    }

private:
    void serve() {
        const Socket client = ::accept(listening_, nullptr, nullptr);
        if (client == no_socket) {
            return;
        }
        std::string got;
        char buffer[4096];
        std::size_t wanted = std::string::npos;
        for (;;) {
            const auto n = ::recv(client, buffer, static_cast<Length>(sizeof buffer), 0);
            if (n <= 0) {
                break;
            }
            got.append(buffer, static_cast<std::size_t>(n));
            const std::size_t end = got.find("\r\n\r\n");
            if (end != std::string::npos && wanted == std::string::npos) {
                head_ = got.substr(0, end);
                wanted = end + 4 + content_length(head_);
            }
            if (wanted != std::string::npos && got.size() >= wanted) {
                break;
            }
        }
        if (wanted != std::string::npos) {
            body_ = got.substr(head_.size() + 4);
        }
        const std::string answer = answer_(head_);
        std::size_t sent = 0;
        while (sent < answer.size()) {
            const auto n = ::send(client, answer.data() + sent,
                                  static_cast<Length>(answer.size() - sent), 0);
            if (n <= 0) {
                break;
            }
            sent += static_cast<std::size_t>(n);
        }
        close_socket(client);
    }

    static std::size_t content_length(const std::string& head) {
        std::string lower;
        for (const char c : head) {
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        const std::size_t at = lower.find("\r\ncontent-length:");
        return at == std::string::npos
                   ? 0
                   : static_cast<std::size_t>(std::strtoull(lower.c_str() + at + 17, nullptr, 10));
    }

    Answer answer_;
    Socket listening_ = no_socket;
    unsigned short port_ = 0;
    std::thread thread_;
    std::string head_;
    std::string body_;
};

} // namespace

GLIDESLOPE_TEST(a_post_sends_its_body_and_headers_byte_for_byte_and_reads_the_answer) {
    // A body of every byte value but none of the HTTP layer's business - a
    // JSON request as a language model's API is asked, with a zero byte and
    // a character outside ASCII in it for good measure.
    std::string body = "{\"input\":\"take off, climb to 3,000 ft and orbit the CBD\"}";
    body += std::string(1, '\0');
    body += "\xC3\xA9";
    const std::string answer_body = "{\"output\":\"a plan\"}";
    OneRequestServer server("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                            "Content-Length: " +
                            std::to_string(answer_body.size()) +
                            "\r\nConnection: close\r\n\r\n" + answer_body);
    HttpRequest request = get(server.url("/v1/responses"));
    request.headers = {{"Content-Type", "application/json"},
                       {"Authorization", "Bearer not-a-real-key"}};
    const HttpResponse r = http_post(request, body);

    check(server.head().rfind("POST /v1/responses HTTP/1.1\r\n", 0) == 0,
          "sent as a POST to its path:\n" + server.head());
    for (const char* header : {"\r\nContent-Type: application/json",
                               "\r\nAuthorization: Bearer not-a-real-key"}) {
        check(server.head().find(header) != std::string::npos,
              std::string("sent with its header") + header + ":\n" + server.head());
    }
    check(server.body() == body, "the body arrived byte for byte: " +
                                     std::to_string(server.body().size()) + " bytes of " +
                                     std::to_string(body.size()));
    check(r.status == 200 &&
              std::string(r.body.begin(), r.body.end()) == answer_body,
          "the answer read back");
}

GLIDESLOPE_TEST(a_get_follows_every_kind_of_redirect_to_the_file_and_reads_its_headers) {
    // A file served by one server, asked of another that answers "it is over
    // there" - each of HTTP's five redirects, and two in a row - as GitHub
    // answers a raw file with a redirect to another host. Both servers are on
    // the loopback address, so nothing leaves the machine and nothing
    // throttles it (github.com answered CI's macOS runners 429).
    std::string file;
    for (int i = 0; i < 3000; ++i) {
        file += static_cast<char>(i * 7 % 256);
    }
    const std::string served = "HTTP/1.1 200 OK\r\nContent-Length: " +
                               std::to_string(file.size()) +
                               "\r\nX-Hop: the file's\r\nConnection: close\r\n\r\n" + file;
    const auto redirect = [](int status, const std::string& to) {
        return "HTTP/1.1 " + std::to_string(status) + " Moved\r\nLocation: " + to +
               "\r\nX-Hop: the redirect's\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
    };
    const auto fetched = [&](const HttpResponse& r, const std::string& how) {
        check(r.status == 200, how + ": status 200 after the redirect, not " +
                                   std::to_string(r.status));
        check(std::string(r.body.begin(), r.body.end()) == file,
              how + ": the file, byte for byte (" + std::to_string(r.body.size()) + " bytes of " +
                  std::to_string(file.size()) + ")");
        check(r.headers.count("x-hop") == 1 && r.headers.at("x-hop") == "the file's",
              how + ": the headers are the file's, not the redirect's");
        check(r.headers.count("location") == 0,
              how + ": none of the redirect's headers kept, its Location among them");
    };
    for (const int status : {301, 302, 303, 307, 308}) {
        OneRequestServer file_server(served);
        OneRequestServer asked(redirect(status, file_server.url("/the/file")));
        const HttpResponse r = http_get(get(asked.url("/raw/file")));
        const std::string how = "a " + std::to_string(status);
        fetched(r, how);
        check(asked.head().rfind("GET /raw/file HTTP/1.1\r\n", 0) == 0,
              how + ": the file asked for first where it was asked:\n" + asked.head());
        check(file_server.head().rfind("GET /the/file HTTP/1.1\r\n", 0) == 0,
              how + ": the file asked for where it pointed:\n" + file_server.head());
    }
    {
        OneRequestServer file_server(served);
        OneRequestServer second(redirect(307, file_server.url("/the/file")));
        OneRequestServer first(redirect(302, second.url("/again")));
        fetched(http_get(get(first.url("/raw/file"))), "two redirects in a row");
        check(second.head().rfind("GET /again HTTP/1.1\r\n", 0) == 0 &&
                  file_server.head().rfind("GET /the/file HTTP/1.1\r\n", 0) == 0,
              "two redirects in a row: each asked for where the one before pointed:\n" +
                  second.head() + "\n" + file_server.head());
    }
}

GLIDESLOPE_TEST(a_post_follows_no_redirect_so_its_key_goes_nowhere_else) {
    // Asked with a key, the server answers "try over there", pointing at a
    // second server. The key must not go there: the redirect is the answer.
    OneRequestServer elsewhere("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
    for (const int status : {301, 302, 303, 307, 308}) {
        OneRequestServer asked("HTTP/1.1 " + std::to_string(status) + " Moved\r\nLocation: " +
                               elsewhere.url("/stolen") +
                               "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        HttpRequest request = get(asked.url("/v1/messages"));
        request.headers = {{"x-api-key", "not-a-real-key"}};
        const HttpResponse r = http_post(request, "{}");
        check(r.status == status, "a " + std::to_string(status) + " is the answer, not followed: " +
                                      std::to_string(r.status));
    }
    check(!elsewhere.asked(), "nothing reached the server redirected to: five redirects, none followed");
}

GLIDESLOPE_TEST(a_header_holding_a_control_character_is_refused_before_anything_is_sent) {
    // Nothing listens at this address, so a request that were made would fail
    // for that; refused, it fails first, and says why.
    std::size_t refused = 0;
    for (const auto& [name, value] :
         std::vector<std::pair<std::string, std::string>>{
             {"Authorization", "Bearer key\r\nX-Smuggled: yes"},
             {"X-Line\nBreak", "value"},
             {"Authorization", std::string("Bearer key") + '\x7F'}}) {
        HttpRequest request = get("http://127.0.0.1:9/");
        request.headers = {{name, value}};
        for (const bool post : {false, true}) {
            try {
                if (post) {
                    (void)http_post(request, "{}");
                } else {
                    (void)http_get(request);
                }
                fail("a header holding a control character was sent");
            } catch (const HttpError& e) {
                const std::string why = e.what();
                check(why.find("holds a control character") != std::string::npos,
                      "refused for the header, not: " + why);
                check(why.find("key") == std::string::npos || name != "Authorization",
                      "and without repeating its value: " + why);
                ++refused;
            }
        }
    }
    check(refused == 6, "three headers, each by GET and by POST: six refused");
}

namespace {

// What the compressed answers below hold, before they were compressed.
const std::string plain_body =
    "{\"said\":\"the same bytes, however they travelled\",\"levels\":[1000,975,950,925,"
    "900,850,800,700,600,500]}";

// `plain_body` gzipped (RFC 1952), made by Python's gzip.compress(mtime=0).
const std::uint8_t gzipped_body[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0x0d, 0x88,
    0x41, 0x0a, 0x80, 0x30, 0x0c, 0x04, 0xbf, 0x12, 0x72, 0xee, 0x21, 0x0a,
    0xb5, 0xb5, 0x5f, 0x11, 0x0f, 0x15, 0x03, 0x0a, 0x11, 0xc1, 0x96, 0x8a,
    0x88, 0x7f, 0x77, 0x0f, 0xc3, 0xec, 0xce, 0xcb, 0x25, 0xef, 0x2b, 0x27,
    0xae, 0x9b, 0x52, 0xc9, 0x87, 0xd2, 0xf2, 0x54, 0x2d, 0x8e, 0xb6, 0xf3,
    0xd6, 0xa6, 0x17, 0xa1, 0x3f, 0x54, 0xaf, 0xdc, 0xd4, 0x4c, 0x57, 0x76,
    0x6c, 0xc8, 0x56, 0x38, 0x4d, 0x9d, 0x88, 0xb8, 0x31, 0x78, 0x37, 0x7a,
    0xb8, 0x87, 0xf1, 0x23, 0x76, 0x84, 0x03, 0x18, 0x80, 0x17, 0x99, 0xbf,
    0x1f, 0x05, 0x40, 0x13, 0xae, 0x65, 0x00, 0x00, 0x00};

// `plain_body` as HTTP's "deflate" is defined - the zlib format, RFC 1950,
// header and Adler-32 around the deflate data - made by Python's
// zlib.compress at level 9. Open-Meteo sends this kind of stream.
const std::uint8_t deflated_body[] = {
    0x78, 0xda, 0x0d, 0x88, 0x41, 0x0a, 0x80, 0x30, 0x0c, 0x04, 0xbf, 0x12,
    0x72, 0xee, 0x21, 0x0a, 0xb5, 0xb5, 0x5f, 0x11, 0x0f, 0x15, 0x03, 0x0a,
    0x11, 0xc1, 0x96, 0x8a, 0x88, 0x7f, 0x77, 0x0f, 0xc3, 0xec, 0xce, 0xcb,
    0x25, 0xef, 0x2b, 0x27, 0xae, 0x9b, 0x52, 0xc9, 0x87, 0xd2, 0xf2, 0x54,
    0x2d, 0x8e, 0xb6, 0xf3, 0xd6, 0xa6, 0x17, 0xa1, 0x3f, 0x54, 0xaf, 0xdc,
    0xd4, 0x4c, 0x57, 0x76, 0x6c, 0xc8, 0x56, 0x38, 0x4d, 0x9d, 0x88, 0xb8,
    0x31, 0x78, 0x37, 0x7a, 0xb8, 0x87, 0xf1, 0x23, 0x76, 0x84, 0x03, 0x18,
    0x80, 0x17, 0x99, 0xbf, 0x1f, 0x86, 0x7f, 0x1d, 0x60};

template <std::size_t N>
std::string answer_encoded(const char* encoding, const std::uint8_t (&body)[N]) {
    return std::string("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                       "Content-Encoding: ") +
           encoding + "\r\nContent-Length: " + std::to_string(N) +
           "\r\nConnection: close\r\n\r\n" +
           std::string(reinterpret_cast<const char*>(body), N);
}

// The value of a request header, by its name in lower case, itself lowered;
// empty if the request has none.
std::string request_header(const std::string& head, const std::string& name) {
    std::string lower;
    for (const char c : head) {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    const std::size_t at = lower.find("\r\n" + name + ":");
    if (at == std::string::npos) {
        return {};
    }
    std::size_t from = at + 2 + name.size() + 1;
    while (from < lower.size() && lower[from] == ' ') {
        ++from;
    }
    return lower.substr(from, lower.find("\r\n", from) - from);
}

void check_plain(const HttpResponse& r, const std::string& what) {
    check(r.status == 200, what + ": status 200, not " + std::to_string(r.status));
    check(std::string(r.body.begin(), r.body.end()) == plain_body,
          what + ": the body as it was before it was compressed, not " +
              std::to_string(r.body.size()) + " bytes beginning with byte " +
              (r.body.empty() ? std::string("none")
                              : std::to_string(static_cast<int>(r.body[0]))));
    check(r.headers.count("content-encoding") == 0,
          what + ": no content-encoding for what was already undone");
    check(r.headers.count("content-length") == 1 &&
              r.headers.at("content-length") == std::to_string(plain_body.size()),
          what + ": a content-length that counts the body handed up");
}

} // namespace

GLIDESLOPE_TEST(a_body_served_gzipped_arrives_as_it_was_before_it_was_gzipped) {
    // Cesium ion's layer.json is kept gzipped and served with
    // `Content-Encoding: gzip` whatever the request said, so this server does
    // the same: whatever the client offered, or did not, it gets gzip.
    OneRequestServer server(answer_encoded("gzip", gzipped_body));
    const HttpResponse r = http_get(get(server.url("/layer.json")));
    std::printf("asked with Accept-Encoding \"%s\"\n",
                request_header(server.head(), "accept-encoding").c_str());
    check_plain(r, "gzipped unasked");
}

GLIDESLOPE_TEST(a_server_that_prefers_deflate_when_offered_it_is_still_read) {
    // Open-Meteo's way: offered deflate, it sends deflate - the zlib format,
    // as HTTP defines it - and gzip only when gzip is all that is offered,
    // and nothing compressed when nothing is. Whatever a client offers it
    // must be able to undo. WinHTTP's own deflate decoder cannot undo the
    // zlib format, and fails the read with E_ABORT: that is what made every
    // Open-Meteo fetch fail on Windows when decompression was first turned on.
    OneRequestServer server(OneRequestServer::Answer([](const std::string& head) {
        const std::string offered = request_header(head, "accept-encoding");
        if (offered.find("deflate") != std::string::npos) {
            return answer_encoded("deflate", deflated_body);
        }
        if (offered.find("gzip") != std::string::npos) {
            return answer_encoded("gzip", gzipped_body);
        }
        return "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
               std::to_string(plain_body.size()) + "\r\nConnection: close\r\n\r\n" +
               plain_body;
    }));
    HttpResponse r;
    try {
        r = http_get(get(server.url("/v1/forecast")));
    } catch (const HttpError& e) {
        fail("offered \"" + request_header(server.head(), "accept-encoding") +
             "\", the answer could not be read: " + e.what());
    }
    const std::string offered = request_header(server.head(), "accept-encoding");
    std::printf("offered \"%s\"\n", offered.c_str());
    check_plain(r, "offered \"" + offered + "\"");
}

GLIDESLOPE_TEST(cesium_ions_layer_json_is_fetched_and_read) {
    // The real thing, with the user's token: where ion keeps Cesium World
    // Terrain (asset 1), and its layer.json - which ion's CDN serves gzipped
    // whether or not it was asked to - read as the JSON it is. Without a
    // token this is skipped, never passed. Nothing below repeats a URL or an
    // error that could hold the token.
    const std::string token = glideslope::platform::cesium_ion_token();
    if (token.empty()) {
        glideslope::test::skip("no Cesium ion token (GLIDESLOPE_CESIUM_ION_TOKEN, or "
                               "cesium-ion-token in the config directory)");
    }
    HttpResponse endpoint;
    try {
        endpoint = http_get(get(glideslope::platform::cesium_ion_api() +
                                "/v1/assets/1/endpoint?access_token=" + token));
    } catch (const HttpError&) {
        if (!glideslope::test::network_required()) {
            glideslope::test::skip("Cesium ion could not be reached");
        }
        fail("Cesium ion could not be reached");
    }
    check(endpoint.status == 200,
          "ion said where asset 1 is: status " + std::to_string(endpoint.status));
    const glideslope::world::Json said = glideslope::world::parse_json(
        std::string(endpoint.body.begin(), endpoint.body.end()));
    const glideslope::world::Json* url = said.find("url");
    const glideslope::world::Json* access = said.find("accessToken");
    check(url != nullptr && access != nullptr, "ion's answer has a url and a token");
    std::string layer = url->string();
    if (layer.empty() || layer.back() != '/') {
        layer += '/';
    }
    layer += "layer.json";

    HttpRequest request = get(layer);
    request.headers = {{"Authorization", "Bearer " + access->string()}};
    HttpResponse r;
    try {
        r = http_get(request);
    } catch (const HttpError&) {
        if (!glideslope::test::network_required()) {
            glideslope::test::skip("ion's layer.json could not be reached");
        }
        fail("ion's layer.json could not be fetched");
    }
    std::printf("fetched %zu bytes of layer.json through %s\n", r.body.size(),
                glideslope::platform::http_client().c_str());
    check(r.status == 200, "layer.json: status " + std::to_string(r.status));
    check(r.headers.count("content-encoding") == 0,
          "no content-encoding left on it: " +
              (r.headers.count("content-encoding") != 0 ? r.headers.at("content-encoding")
                                                        : std::string()));
    check(!r.body.empty() && r.body[0] != 0x1f, "not gzip's magic: it was undone");
    check(r.headers.count("content-length") == 1 &&
              r.headers.at("content-length") == std::to_string(r.body.size()),
          "a content-length that counts the body handed up");
    glideslope::world::Json doc;
    try {
        doc = glideslope::world::parse_json(std::string(r.body.begin(), r.body.end()));
    } catch (const glideslope::world::JsonError& e) {
        fail(std::string("layer.json is not JSON: ") + e.what());
    }
    const glideslope::world::Json* format = doc.find("format");
    check(format != nullptr && format->kind() == glideslope::world::Json::Kind::string &&
              format->string() == "quantized-mesh-1.0",
          "a quantized-mesh terrain's layer.json");
    const glideslope::world::Json* tiles = doc.find("tiles");
    check(tiles != nullptr && tiles->kind() == glideslope::world::Json::Kind::array &&
              !tiles->array().empty(),
          "naming where its tiles are");
    const glideslope::world::Json* available = doc.find("available");
    check(available != nullptr &&
              available->kind() == glideslope::world::Json::Kind::array &&
              available->array().size() > 10,
          "and which are available, level by level");
}

// **A credential in a URL is withheld from whatever reports it**: each of the
// six query parameters a key or token rides in, first in the query, after
// another, after # and after `&amp;`, in any case; percent-escaped, as a URL
// inside another's query; a bearer token; and the three headers that carry
// one - and nothing else of the text is changed. HttpError's message passes through
// the same, since it names the URL that failed.
GLIDESLOPE_TEST(a_key_or_token_in_a_url_or_header_is_withheld_from_what_reports_it) {
    using glideslope::platform::without_credentials;
    const std::string secret = "AIzaFAKE-not_a.key~0%2B9";
    const std::vector<std::string> names{"key", "access_token", "token",
                                         "api_key", "apikey", "password"};
    std::size_t walked = 0;
    for (const std::string& name : names) {
        for (const std::string& spelt : {name, std::string(1, static_cast<char>(
                                                   std::toupper(name[0]))) +
                                                   name.substr(1)}) {
            for (const char* before : {"?", "?session=s&", "#", "?session=s&amp;"}) {
                const std::string url = "Received status code 429 for tileset "
                                        "https://tile.example/v1/root.json" +
                                        std::string(before) + spelt + "=" + secret +
                                        "&session=kept";
                const std::string said = without_credentials(url);
                check(said.find(secret) == std::string::npos,
                      spelt + " after " + before + " is withheld: " + said);
                check(said == "Received status code 429 for tileset "
                              "https://tile.example/v1/root.json" +
                                  std::string(before) + spelt + "=(withheld)&session=kept",
                      "and nothing else is changed: " + said);
                ++walked;
            }
        }
    }
    check(walked == names.size() * 2 * 4 && walked == 48,
          "48 spellings walked: six names, two cases, four places");

    for (const char* escaped : {"%3F", "%26", "%3f", "%23"}) {
        const std::string url = "https://x.example/go?to=https%3A%2F%2Ft.example%2Froot.json" +
                                std::string(escaped) + "key%3D" + secret +
                                "%26session%3Dkept";
        check(without_credentials(url) ==
                  "https://x.example/go?to=https%3A%2F%2Ft.example%2Froot.json" +
                      std::string(escaped) + "key%3D(withheld)%26session%3Dkept",
              std::string("a key after ") + escaped + " is withheld: " +
                  without_credentials(url));
    }

    check(without_credentials("Authorization: Bearer " + secret + "\nnext") ==
              "Authorization: (withheld)\nnext",
          "an Authorization header, to the end of its line");
    check(without_credentials("x-goog-api-key: " + secret) == "x-goog-api-key: (withheld)",
          "Google's key header");
    check(without_credentials("Proxy-Authorization: Basic " + secret) ==
              "Proxy-Authorization: (withheld)",
          "a proxy's Authorization header");
    check(without_credentials("sent bearer " + secret + " to it") ==
              "sent bearer (withheld) to it",
          "a bearer token on its own");
    // Not a credential: a parameter merely ending in one of the names, and
    // the word key in prose.
    const std::string kept = "https://x.example/a?monkey=1&keys=2 and the key=3";
    check(without_credentials(kept) == kept, "nothing that is not a credential is touched");

    const glideslope::platform::HttpError error("https://api.example/v1/assets/1/"
                                                "endpoint?access_token=" +
                                                secret + ": no answer");
    check(std::string(error.what()).find(secret) == std::string::npos &&
              std::string(error.what()) ==
                  "https://api.example/v1/assets/1/endpoint?access_token=(withheld): "
                  "no answer",
          std::string("an HttpError withholds it: ") + error.what());
}

namespace {

// **A server that keeps its connections**, on the loopback address: every
// connection is served on a thread of its own, a request after another on
// it, each answered with `body` and its length and no "Connection: close",
// until the client closes it; and it counts the connections it accepts.
class KeptConnectionServer {
public:
    explicit KeptConnectionServer(std::string body) : body_(std::move(body)) {
#ifdef _WIN32
        WSADATA data;
        ::WSAStartup(MAKEWORD(2, 2), &data);
#endif
        listening_ = ::socket(AF_INET, SOCK_STREAM, 0);
        check(listening_ != no_socket, "a socket to listen on");
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        at.sin_port = 0;
        check(::bind(listening_, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0 &&
                  ::listen(listening_, 16) == 0,
              "listening on the loopback address");
        socklen_t size = sizeof at;
        ::getsockname(listening_, reinterpret_cast<sockaddr*>(&at), &size);
        port_ = ntohs(at.sin_port);
        thread_ = std::thread([this] { accept_all(); });
    }
    ~KeptConnectionServer() {
#ifndef _WIN32
        ::shutdown(listening_, SHUT_RDWR);
#endif
        close_socket(listening_);
        thread_.join();
        // The client keeps its connections open for its next request: each
        // is shut down here, or its thread waits on it for good.
        for (const Socket client : clients_) {
#ifdef _WIN32
            ::shutdown(client, SD_BOTH);
#else
            ::shutdown(client, SHUT_RDWR);
#endif
        }
        for (std::thread& t : served_) {
            t.join();
        }
        for (const Socket client : clients_) {
            close_socket(client);
        }
    }
    KeptConnectionServer(const KeptConnectionServer&) = delete;
    KeptConnectionServer& operator=(const KeptConnectionServer&) = delete;
    std::string url(const std::string& path) const {
        return "http://127.0.0.1:" + std::to_string(port_) + path;
    }
    int connections() const {
        return connections_.load();
    }
    int answered() const {
        return answered_.load();
    }

private:
    void accept_all() {
        for (;;) {
            const Socket client = ::accept(listening_, nullptr, nullptr);
            if (client == no_socket) {
                return;
            }
            ++connections_;
            clients_.push_back(client);
            served_.emplace_back([this, client] { serve(client); });
        }
    }
    void serve(Socket client) {
        std::string got;
        char buffer[4096];
        for (;;) {
            const std::size_t end = got.find("\r\n\r\n");
            if (end == std::string::npos) {
                const auto n = ::recv(client, buffer, static_cast<Length>(sizeof buffer), 0);
                if (n <= 0) {
                    break; // the client has closed it
                }
                got.append(buffer, static_cast<std::size_t>(n));
                continue;
            }
            got.erase(0, end + 4); // a GET has no body
            const std::string answer = "HTTP/1.1 200 OK\r\nContent-Length: " +
                                       std::to_string(body_.size()) + "\r\n\r\n" + body_;
            // Counted before it is sent: the client, once it has read the
            // last answer, may ask the count before this thread runs again.
            ++answered_;
            std::size_t sent = 0;
            while (sent < answer.size()) {
                const auto n = ::send(client, answer.data() + sent,
                                      static_cast<Length>(answer.size() - sent), 0);
                if (n <= 0) {
                    break;
                }
                sent += static_cast<std::size_t>(n);
            }
        }
    }

    std::string body_;
    Socket listening_ = no_socket;
    unsigned short port_ = 0;
    std::thread thread_;
    std::vector<std::thread> served_;
    std::vector<Socket> clients_; // the accepting thread's, then the destructor's
    std::atomic<int> connections_{0};
    std::atomic<int> answered_{0};
};

} // namespace

// **A GET after another goes over the connection the last left open,
// whichever thread asks, and GETs on several threads at once are each
// answered whole**: of a server that keeps its connections, ten GETs - five
// from one thread and then five from another - are answered over one
// connection; and forty more - ten from each of four threads at once - are
// each answered with the body asked for, over at most three more: four at
// once, the first of them on the one already open. **On macOS the count is
// bounded, not exact**: NSURLSession says a request is complete before its
// connection may be lent again, and when is its own affair, so one that
// follows at once may open another - ten went over three there, and all fifty
// over seven (CI run 53130361580). There each half of the test is held to
// half as many connections as GETs, where none kept is one each. Made with a
// connection each, a cold start's ranged reads of the DEM paid a new
// connection to the bucket every time; and libcurl does not support one
// pool of connections for threads asking at once, as Cesium Native's
// workers do (docs/status/2027-01-01-a-cold-starts-dem-fetched-over-kept-
// connections.md).
GLIDESLOPE_TEST(every_get_after_another_goes_over_the_connection_it_left_and_threads_at_once_are_each_answered) {
    KeptConnectionServer server("kept");
    std::mutex mutex;
    std::string wrong;
    const auto gets = [&](int n, const std::string& who) {
        for (int i = 0; i < n; ++i) {
            HttpRequest request;
            request.url = server.url("/" + who + "-block-" + std::to_string(i));
            try {
                const HttpResponse r = http_get(request);
                if (r.status != 200 || std::string(r.body.begin(), r.body.end()) != "kept") {
                    const std::lock_guard lock(mutex);
                    wrong += " " + who + " answered " + std::to_string(r.status);
                }
            } catch (const HttpError& e) {
                const std::lock_guard lock(mutex);
                wrong += std::string(" ") + e.what();
            }
        }
    };
    std::thread([&] { gets(5, "first"); }).join();
    std::thread([&] { gets(5, "second"); }).join();
    const int one_after_another = server.connections();
    std::vector<std::thread> at_once;
    for (int t = 0; t < 4; ++t) {
        at_once.emplace_back([&, t] { gets(10, "at-once-" + std::to_string(t)); });
    }
    for (std::thread& t : at_once) {
        t.join();
    }
    std::printf("  ten one thread after another over %d connections; %d answered in all over %d\n",
                one_after_another, server.answered(), server.connections());
    check(wrong.empty(), "every GET answered whole:" + wrong);
    check(server.answered() == 50, std::to_string(server.answered()) + " of 50 answered");
#ifdef __APPLE__
    constexpr int most_one_after_another = 5;
    constexpr int most_in_all = 25;
#else
    constexpr int most_one_after_another = 1;
    constexpr int most_in_all = 4;
#endif
    check(one_after_another <= most_one_after_another,
          "five and five, one thread after another, over " +
              std::to_string(most_one_after_another) + " at most, not " +
              std::to_string(one_after_another));
    check(server.connections() <= most_in_all,
          "and four threads at once, over " + std::to_string(most_in_all) +
              " in all at most, not " + std::to_string(server.connections()));
}
