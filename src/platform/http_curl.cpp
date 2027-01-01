// Linux: the system's libcurl, loaded at run time.
//
// Linked at build time it would be one more development package on every
// build machine, and one more shared library the package names and every
// machine must have in a compatible version. Loaded at run time, the program
// builds and starts without it, and asks only when a download is wanted - and
// libcurl.so.4's interface has not changed incompatibly since 2006. The
// options used are its oldest and most stable.

#include "platform/http.hpp"

#include <dlfcn.h>

#include <cctype>
#include <csignal>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace glideslope::platform {

namespace {

using Handle = void*;

// The option and information numbers from curl.h: fixed by libcurl's ABI.
enum : int {
    curlopt_writedata = 10001,
    curlopt_url = 10002,
    curlopt_errorbuffer = 10010,
    curlopt_postfields = 10015,
    curlopt_postfieldsize = 60,
    curlopt_useragent = 10018,
    curlopt_headerdata = 10029,
    curlopt_httpheader = 10023,
    curlopt_accept_encoding = 10102,
    curlopt_low_speed_limit = 19,
    curlopt_low_speed_time = 20,
    curlopt_followlocation = 52,
    curlopt_maxredirs = 68,
    curlopt_connecttimeout = 78,
    curlopt_nosignal = 99,
    curlopt_noprogress = 43,
    curlopt_xferinfodata = 10057,
    curlopt_xferinfofunction = 20219,
    curlopt_writefunction = 20011,
    curlopt_headerfunction = 20079,
    curlopt_share = 10100,
    curlinfo_response_code = 0x200002,
    curl_global_default = 3,
    curlshopt_share = 1,
    curlshopt_lockfunc = 3,
    curlshopt_unlockfunc = 4,
    curl_lock_data_dns = 3,
    curl_lock_data_ssl_session = 4,
    // One past the last of libcurl's lock data, CURL_LOCK_DATA_LAST.
    curl_lock_data_count = 8,
};

struct Curl {
    void* library = nullptr;
    int (*global_init)(long) = nullptr;
    Handle (*easy_init)() = nullptr;
    int (*easy_setopt)(Handle, int, ...) = nullptr;
    int (*easy_perform)(Handle) = nullptr;
    int (*easy_getinfo)(Handle, int, ...) = nullptr;
    void (*easy_cleanup)(Handle) = nullptr;
    void* (*slist_append)(void*, const char*) = nullptr;
    void (*slist_free_all)(void*) = nullptr;
    const char* (*easy_strerror)(int) = nullptr;
    const char* (*version)() = nullptr;
    void (*easy_reset)(Handle) = nullptr;
    Handle (*share_init)() = nullptr;
    int (*share_setopt)(Handle, int, ...) = nullptr;
    // **Every request's DNS and TLS sessions, shared** by every handle, as
    // libcurl supports: a TLS session resumed saves a round trip of its
    // handshake. Connections are not in it: libcurl does not support sharing
    // them between threads at once (CURLSHOPT_SHARE, CURL_LOCK_DATA_CONNECT),
    // and Cesium Native's workers ask at once; each handle keeps its own,
    // lent to one request at a time (HandlePool). Null where the system's
    // libcurl cannot share.
    Handle share = nullptr;
    std::string error;
};

// libcurl's lock for a kind of shared data, a mutex for each kind. Only DNS
// and TLS sessions are shared (curl_lock_data_dns, _ssl_session); libcurl's
// own share lock, for anything else it locks, takes the first.
std::mutex& share_mutex(int data) {
    static std::mutex mutexes[curl_lock_data_count];
    return mutexes[data >= 0 && data < curl_lock_data_count ? data : 0];
}

void share_lock(Handle, int data, int, void*) {
    share_mutex(data).lock();
}

void share_unlock(Handle, int data, void*) {
    share_mutex(data).unlock();
}

template <typename F> F symbol(void* library, const char* name) {
    // dlsym gives an object pointer; POSIX guarantees it converts to a
    // function pointer, which C++ can only say with reinterpret_cast.
    return reinterpret_cast<F>(dlsym(library, name));
}

const Curl& curl() {
    static Curl c;
    static std::once_flag once;
    std::call_once(once, [] {
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"}) {
            c.library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
            if (c.library != nullptr) {
                break;
            }
        }
        if (c.library == nullptr) {
            c.error =
                "no libcurl on this system (libcurl.so.4); install libcurl to download";
            return;
        }
        c.global_init = symbol<int (*)(long)>(c.library, "curl_global_init");
        c.easy_init = symbol<Handle (*)()>(c.library, "curl_easy_init");
        c.easy_setopt =
            symbol<int (*)(Handle, int, ...)>(c.library, "curl_easy_setopt");
        c.easy_perform = symbol<int (*)(Handle)>(c.library, "curl_easy_perform");
        c.easy_getinfo =
            symbol<int (*)(Handle, int, ...)>(c.library, "curl_easy_getinfo");
        c.easy_cleanup = symbol<void (*)(Handle)>(c.library, "curl_easy_cleanup");
        c.easy_strerror = symbol<const char* (*)(int)>(c.library, "curl_easy_strerror");
        c.slist_append =
            symbol<void* (*)(void*, const char*)>(c.library, "curl_slist_append");
        c.slist_free_all = symbol<void (*)(void*)>(c.library, "curl_slist_free_all");
        c.version = symbol<const char* (*)()>(c.library, "curl_version");
        if (c.global_init == nullptr || c.easy_init == nullptr ||
            c.easy_setopt == nullptr || c.easy_perform == nullptr ||
            c.easy_getinfo == nullptr || c.easy_cleanup == nullptr ||
            c.easy_strerror == nullptr || c.version == nullptr ||
            c.slist_append == nullptr || c.slist_free_all == nullptr) {
            c.error = "the system's libcurl lacks the functions it should have";
            return;
        }
        if (c.global_init(curl_global_default) != 0) {
            c.error = "libcurl would not initialise";
            return;
        }
        c.easy_reset = symbol<void (*)(Handle)>(c.library, "curl_easy_reset");
        c.share_init = symbol<Handle (*)()>(c.library, "curl_share_init");
        c.share_setopt = symbol<int (*)(Handle, int, ...)>(c.library, "curl_share_setopt");
        if (c.share_init != nullptr && c.share_setopt != nullptr) {
            Handle share = c.share_init();
            if (share != nullptr &&
                c.share_setopt(share, curlshopt_lockfunc, &share_lock) == 0 &&
                c.share_setopt(share, curlshopt_unlockfunc, &share_unlock) == 0 &&
                c.share_setopt(share, curlshopt_share, static_cast<long>(curl_lock_data_dns)) == 0 &&
                c.share_setopt(share, curlshopt_share,
                               static_cast<long>(curl_lock_data_ssl_session)) == 0) {
                c.share = share;
            }
            // A share that would not be set up is left, never cleaned up:
            // nothing uses it, and its cleanup is not among the functions
            // loaded.
        }
        // Every request is made with CURLOPT_NOSIGNAL, as threads must, and
        // then ignoring SIGPIPE is the program's to do, not libcurl's: TLS
        // writing to a connection the server has closed raises it, and by
        // default it ends the process.
        std::signal(SIGPIPE, SIG_IGN);
    });
    if (!c.error.empty()) {
        throw HttpError(c.error);
    }
    return c;
}

struct Transfer {
    HttpResponse response;
    std::uint64_t max_body = 0;
    bool too_big = false;
    const HttpRequest* request = nullptr;
    bool given_up = false;
};

// **Asked about often, even when nothing arrives**: libcurl calls this many
// times a second while bytes flow and about once a second while none do, so
// an abandoned transfer ends within a second whatever it is waiting on.
// Returning non-zero is what ends it.
int on_progress(void* user, std::int64_t, std::int64_t, std::int64_t, std::int64_t) {
    auto* t = static_cast<Transfer*>(user);
    if (abandoned(*t->request)) {
        t->given_up = true;
        return 1;
    }
    return 0;
}

std::size_t on_body(const char* data, std::size_t size, std::size_t count, void* user) {
    auto* t = static_cast<Transfer*>(user);
    const std::size_t n = size * count;
    if (t->response.body.size() + n > t->max_body) {
        t->too_big = true;
        return 0; // abandons the transfer
    }
    t->response.body.insert(t->response.body.end(), data, data + n);
    return n;
}

std::size_t on_header(const char* data, std::size_t size, std::size_t count,
                      void* user) {
    auto* t = static_cast<Transfer*>(user);
    const std::size_t n = size * count;
    std::string line(data, n);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) {
        line.pop_back();
    }
    // Each response of a redirect chain starts with its status line; only the
    // last response's headers are kept.
    if (line.rfind("HTTP/", 0) == 0) {
        t->response.headers.clear();
        return n;
    }
    const auto colon = line.find(':');
    if (colon != std::string::npos) {
        std::string name = line.substr(0, colon);
        for (char& ch : name) {
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        std::size_t start = colon + 1;
        while (start < line.size() && line[start] == ' ') {
            ++start;
        }
        t->response.headers[name] = line.substr(start);
    }
    return n;
}

} // namespace

std::string http_client() {
    return std::string("libcurl ") + curl().version();
}

namespace {

// **Easy handles kept for the next request, lent one request at a time**: a
// handle keeps the connections its requests left open, so a request after
// another to the same host goes over the one the last left - whichever thread
// asks, since the handle given back last is lent first. A handle is never
// lent twice at once: libcurl supports a handle on any thread but on one at a
// time, and does not support one pool of connections for threads asking at
// once (CURLSHOPT_SHARE, CURL_LOCK_DATA_CONNECT) - Cesium Native's workers
// ask at once. Made fresh each time, every one of a cold start's ranged reads
// of the DEM opened its own connection to the bucket in Frankfurt - TCP's
// handshake, TLS's and slow start, 2.7 s a range from here
// (docs/status/2026-12-05-the-client-fetches-only-the-dems-blocks.md); kept
// on one thread each, the terrain's eight workers, which read the DEM in
// turn, still opened eight. Where this libcurl has no curl_easy_reset,
// nothing is kept: each request makes a handle of its own, as before.
//
// **Kept by the host they last asked**: a request is lent a handle whose
// connection is to its own host where one is kept. One pool for every host
// lent the DEM's reads handles whose connections were to the imagery's host,
// which Cesium Native's workers were asking at the same time, and the DEM
// fetch was not halved (docs/status/2027-01-01-a-cold-starts-dem-fetched-
// over-kept-connections.md).
class HandlePool {
public:
    // The most kept for a host; past it a handle given back is let go.
    static constexpr std::size_t most = 8;
    Handle lend(const Curl& c, const std::string& url) {
        {
            const std::lock_guard lock(mutex_);
            auto& kept = kept_[host_of(url)];
            if (!kept.empty()) {
                const Handle h = kept.back();
                kept.pop_back();
                return h;
            }
        }
        return c.easy_init();
    }
    void give_back(const Curl& c, const std::string& url, Handle h) {
        if (c.easy_reset == nullptr) {
            c.easy_cleanup(h);
            return;
        }
        c.easy_reset(h);
        const std::lock_guard lock(mutex_);
        auto& kept = kept_[host_of(url)];
        if (kept.size() < most) {
            kept.push_back(h);
            return;
        }
        c.easy_cleanup(h);
    }
    // A URL's scheme, host and port: all of it before its path.
    static std::string host_of(const std::string& url) {
        const std::size_t scheme = url.find("://");
        const std::size_t path = url.find('/', scheme == std::string::npos ? 0 : scheme + 3);
        return url.substr(0, path);
    }

private:
    std::mutex mutex_;
    std::map<std::string, std::vector<Handle>> kept_;
};

// Never destroyed: a handle kept is let go only with the process, whose
// connections close with it.
HandlePool& handle_pool() {
    static HandlePool* pool = new HandlePool;
    return *pool;
}

// A GET, or a POST of `body` where there is one.
HttpResponse perform(const HttpRequest& request, const std::string* body) {
    refuse_unsafe_headers(request);
    // Before the handle is made, so that nothing is left to clean up.
    if (abandoned(request)) {
        throw HttpError(request.url + ": given up before it began");
    }
    const Curl& c = curl();
    const Handle handle = handle_pool().lend(c, request.url);
    if (handle == nullptr) {
        throw HttpError("libcurl would not make a handle");
    }
    const auto let_go = [&] { handle_pool().give_back(c, request.url, handle); };
    Transfer transfer;
    transfer.max_body = request.max_body;
    transfer.request = &request;
    char error[256] = {};
    c.easy_setopt(handle, curlopt_url, request.url.c_str());
    c.easy_setopt(handle, curlopt_useragent, request.user_agent.c_str());
    // Every encoding libcurl can undo, undone by it: a body arrives plain
    // whatever the server chose to compress it with.
    c.easy_setopt(handle, curlopt_accept_encoding, "");
    // A GET follows redirects; a POST does not (http.hpp says why).
    c.easy_setopt(handle, curlopt_followlocation, body == nullptr ? 1L : 0L);
    c.easy_setopt(handle, curlopt_maxredirs, 10L);
    c.easy_setopt(handle, curlopt_nosignal, 1L);
    c.easy_setopt(handle, curlopt_connecttimeout,
                  static_cast<long>(request.connect_timeout_seconds));
    c.easy_setopt(handle, curlopt_low_speed_limit, 1L);
    c.easy_setopt(handle, curlopt_low_speed_time,
                  static_cast<long>(request.stall_timeout_seconds));
    c.easy_setopt(handle, curlopt_errorbuffer, error);
    c.easy_setopt(handle, curlopt_noprogress, 0L);
    c.easy_setopt(handle, curlopt_xferinfofunction, &on_progress);
    c.easy_setopt(handle, curlopt_xferinfodata, &transfer);
    c.easy_setopt(handle, curlopt_writefunction, &on_body);
    c.easy_setopt(handle, curlopt_writedata, &transfer);
    c.easy_setopt(handle, curlopt_headerfunction, &on_header);
    c.easy_setopt(handle, curlopt_headerdata, &transfer);
    if (c.share != nullptr) {
        c.easy_setopt(handle, curlopt_share, c.share);
    }
    // The request's own headers, if it has any. libcurl wants "name: value"
    // lines, and owns none of them: the list is freed after the transfer.
    void* sent = nullptr;
    for (const auto& [name, value] : request.headers) {
        const std::string line = name + ": " + value;
        void* grown = c.slist_append(sent, line.c_str());
        if (grown == nullptr) {
            c.slist_free_all(sent);
            let_go();
            throw HttpError(request.url + ": libcurl would not take the header " +
                            name);
        }
        sent = grown;
    }
    if (sent != nullptr) {
        c.easy_setopt(handle, curlopt_httpheader, sent);
    }
    // A body to POST, which libcurl reads from here - not copied - during the
    // transfer; its size given, so that it may hold a zero byte.
    if (body != nullptr) {
        c.easy_setopt(handle, curlopt_postfieldsize, static_cast<long>(body->size()));
        c.easy_setopt(handle, curlopt_postfields, body->data());
    }
    const int result = c.easy_perform(handle);
    long status = 0;
    c.easy_getinfo(handle, curlinfo_response_code, &status);
    // Given back reset: nothing of this request - its header list, its
    // buffers, its callbacks' data - is left pointed at.
    let_go();
    c.slist_free_all(sent);
    if (transfer.given_up) {
        throw HttpError(request.url + ": given up, unfinished");
    }
    if (transfer.too_big) {
        throw HttpError(request.url + ": the body is more than " +
                        std::to_string(request.max_body) + " bytes");
    }
    if (result != 0) {
        throw HttpError(request.url + ": " +
                        (error[0] != '\0' ? error : c.easy_strerror(result)));
    }
    transfer.response.status = static_cast<int>(status);
    // libcurl undid whatever encoding it understood, so those two headers
    // would describe the wire and not the body. See HttpResponse.
    transfer.response.headers.erase("content-encoding");
    transfer.response.headers["content-length"] =
        std::to_string(transfer.response.body.size());
    return std::move(transfer.response);
}

} // namespace

HttpResponse http_get(const HttpRequest& request) {
    return perform(request, nullptr);
}

HttpResponse http_post(const HttpRequest& request, const std::string& body) {
    return perform(request, &body);
}

} // namespace glideslope::platform
