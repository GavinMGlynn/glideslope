#include "world/download.hpp"

#include "platform/paths.hpp"
#include "world/digest.hpp"
#include "world/json.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <thread>
#include <tuple>

namespace glideslope::world {

namespace {

// The flag of the FetchesGivenUp living on this thread, if one is.
thread_local const std::atomic<bool>* given_up_when = nullptr;

bool given_up() {
    return given_up_when != nullptr && given_up_when->load();
}

bool there(const std::filesystem::path& path) {
    try {
        return file_is_there(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

platform::HttpResponse get(const Fetch& fetch, const std::string& url) {
    platform::HttpResponse r;
    try {
        r = fetch_with_retries(fetch, url);
    } catch (const platform::HttpError& e) {
        throw DemError(std::string("could not download: ") + e.what());
    }
    if (r.status != 200) {
        throw DemError("could not download " + url + ": status " +
                       std::to_string(r.status));
    }
    return r;
}

// A response's Retry-After, if it is in seconds, as the wait it asks for -
// never more than retry_after_limit. Nothing if there is none, or it is a
// date or not a number.
std::optional<std::chrono::milliseconds> retry_after_seconds(const platform::HttpResponse& r) {
    const auto header = r.headers.find("retry-after");
    if (header == r.headers.end()) {
        return std::nullopt;
    }
    const std::string& value = header->second;
    const std::size_t first = value.find_first_not_of(" \t");
    const std::size_t last = value.find_last_not_of(" \t");
    if (first == std::string::npos) {
        return std::nullopt;
    }
    const long long limit_s =
        std::chrono::duration_cast<std::chrono::seconds>(retry_after_limit).count();
    long long seconds = 0;
    for (std::size_t i = first; i <= last; ++i) {
        const char c = value[i];
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        // Past the limit is the limit, however many digits follow.
        seconds = std::min(seconds * 10 + (c - '0'), limit_s);
    }
    return std::chrono::milliseconds(seconds * 1000);
}

// What reading the file at `path` against its pin found.
struct Pinned {
    bool whole = false;
    // The file read, if one was.
    std::optional<FileIdentity> read;
};

// Whether the file at `path` is whole: its SHA-256 is `sha256`. One that
// cannot be read, or has gone since it was seen, is not, and nothing was read.
Pinned read_pinned(const std::filesystem::path& path, const std::string& sha256) {
    try {
        const FileSource file(path);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file.size()));
        file.read(0, bytes);
        return {sha256_hex(bytes) == sha256, file.identity()};
    } catch (const ByteSourceError&) {
        return {};
    }
}

void taken_away(const std::filesystem::path& path, const std::optional<FileIdentity>& read) {
    try {
        take_away(path, read);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

// A response's ETag, without its quotes and in lower case. Throws DemError
// if it has none.
std::string etag_of(const std::string& url, const platform::HttpResponse& r) {
    const auto etag = r.headers.find("etag");
    if (etag == r.headers.end()) {
        throw DemError(url + " arrived with no ETag to check it against");
    }
    std::string tag = etag->second;
    if (tag.size() >= 2 && tag.front() == '"' && tag.back() == '"') {
        tag = tag.substr(1, tag.size() - 2);
    }
    for (char& ch : tag) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    // **From a stand-in, a plain MD5 or nothing** (dem_source_allowed):
    // the multipart form, unchecked from the bucket, is refused there.
    if (tag.find('-') != std::string::npos && !platform::dem_source().empty()) {
        throw DemError(url + " arrived from GLIDESLOPE_DEM_SOURCE with the ETag " +
                       tag + ", not its MD5");
    }
    return tag;
}

// A whole DEM file's body checked against its ETag. S3 gives a file uploaded
// whole its MD5 as its ETag. One uploaded in parts has an ETag with a dash,
// which is not a digest of the file, and then TLS is all there is to trust.
// Throws DemError.
void check_whole(const std::string& url, const platform::HttpResponse& r) {
    const std::string tag = etag_of(url, r);
    if (tag.find('-') == std::string::npos) {
        const std::string md5 = md5_hex(r.body);
        if (md5 != tag) {
            throw DemError(url + " arrived damaged: its MD5 is " + md5 +
                           " and its ETag says " + tag);
        }
    }
}

std::filesystem::path dem_dataset_dir(const std::filesystem::path& cache,
                                      DemDataset dataset) {
    return cache /
           (dataset == DemDataset::glo30 ? "copernicus-dem-30m" : "copernicus-dem-90m");
}

} // namespace

bool put_in_place(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        throw DemError("cannot create " + path.parent_path().string() + ": " +
                       error.message());
    }
    static std::atomic<unsigned long long> writes{0};
    std::filesystem::path part = path;
    part += ".part." + std::to_string(std::random_device{}()) + "-" +
            std::to_string(writes++);
    try {
        write_durably(part, bytes);
    } catch (const ByteSourceError& e) {
        std::filesystem::remove(part, error);
        throw DemError(e.what());
    }
    bool put = false;
    try {
        put = move_into_place_unless_there(part, path);
    } catch (const ByteSourceError& e) {
        // Taken away if it is still there; the move's failure is what is said.
        std::filesystem::remove(part, error);
        throw DemError(e.what());
    }
    if (!put) {
        std::filesystem::remove(part, error);
        if (error) {
            throw DemError(path.string() + " was there already, but this writer's " +
                           part.string() + " cannot be removed: " + error.message());
        }
    }
    return put;
}

FetchesGivenUp::FetchesGivenUp(const std::atomic<bool>& flag) : before_(given_up_when) {
    given_up_when = &flag;
}

FetchesGivenUp::~FetchesGivenUp() {
    given_up_when = before_;
}

void wait_before_trying_again(std::chrono::milliseconds wait,
                              const std::function<void()>& waiting) {
    // In slices, each short enough that a flag raised is seen at once.
    const auto until = std::chrono::steady_clock::now() + wait;
    for (bool first = true;; first = false) {
        if (given_up()) {
            throw FetchGivenUp("the fetch was given up");
        }
        if (first && waiting) {
            waiting();
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= until) {
            return;
        }
        std::this_thread::sleep_for(
            std::min<std::chrono::steady_clock::duration>(until - now, given_up_slice));
    }
}

platform::HttpResponse fetch_with_retries(const Fetch& fetch, const std::string& url,
                                          int attempts,
                                          std::chrono::milliseconds wait,
                                          const Sleep& sleep) {
    for (int attempt = 1;; ++attempt) {
        std::chrono::milliseconds this_wait = wait;
        try {
            platform::HttpResponse r = fetch(url);
            const bool turned_away = r.status == 429;
            const bool failed =
                r.status >= 500 || turned_away || (r.status == 200 && r.body.empty());
            if (!failed || attempt >= attempts) {
                return r;
            }
            // A 429 waits what it asks, or the backoff, and never more
            // than retry_after_limit either way.
            if (turned_away) {
                if (const auto asked = retry_after_seconds(r)) {
                    this_wait = *asked;
                }
                this_wait = std::min(this_wait, retry_after_limit);
            }
        } catch (const platform::HttpError&) {
            if (attempt >= attempts) {
                throw;
            }
        }
        if (sleep) {
            sleep(this_wait);
        } else {
            wait_before_trying_again(this_wait);
        }
        wait *= 2;
    }
}

bool weather_service_allowed(const std::string& service) {
    const auto rest_is = [&](std::size_t from, bool any_host) {
        std::size_t at = from;
        if (any_host) {
            while (at < service.size() &&
                   (std::isalnum(static_cast<unsigned char>(service[at])) != 0 ||
                    service[at] == '.' || service[at] == '-')) {
                ++at;
            }
            if (at == from) {
                return false;
            }
        }
        if (at == service.size()) {
            return true;
        }
        if (service[at] != ':' || at + 1 == service.size() || service.size() - at > 6) {
            return false;
        }
        for (std::size_t i = at + 1; i < service.size(); ++i) {
            if (std::isdigit(static_cast<unsigned char>(service[i])) == 0) {
                return false;
            }
        }
        return true;
    };
    for (const std::string loopback : {"http://127.0.0.1", "http://localhost"}) {
        if (service.rfind(loopback, 0) == 0) {
            return rest_is(loopback.size(), false);
        }
    }
    const std::string https = "https://";
    return service.rfind(https, 0) == 0 && rest_is(https.size(), true);
}

bool answered_json(std::string_view text, const std::string& url, int attempt) {
    // Plainly not JSON: nothing, or what JSON never begins with - "<" for a
    // page of HTML. Only that is taken for the service not answering; what
    // begins as JSON and does not parse may be our parser's fault, and is
    // never let become a skip.
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    const bool plainly_not = first == std::string_view::npos ||
                             (text[first] != '{' && text[first] != '[');
    std::string why;
    if (plainly_not) {
        why = first == std::string_view::npos
                  ? "it was empty"
                  : "it began with byte " +
                        std::to_string(static_cast<unsigned char>(text[first])) +
                        " at byte " + std::to_string(first);
    } else {
        try {
            (void)parse_json(text);
            return true;
        } catch (const JsonError& e) {
            why = e.what();
        }
    }
    if (attempt >= parse_attempts) {
        if (plainly_not) {
            throw ServiceUnavailable("could not download " + url +
                                     ": its answer was not JSON (" + why + ")");
        }
        throw DemError(url + ": its answer began as JSON and did not parse (" + why + ")");
    }
    wait_before_trying_again(parse_wait * attempt);
    return false;
}

std::string weather_host(const std::string& own) {
    std::string instead = platform::weather_service();
    if (instead.empty()) {
        return own;
    }
    if (!weather_service_allowed(instead)) {
        throw std::runtime_error("GLIDESLOPE_WEATHER_SERVICE is \"" + instead +
                                 "\": it must be an https:// host, or http:// to "
                                 "127.0.0.1 or localhost");
    }
    return instead;
}

Fetch http_fetch() {
    return [](const std::string& url) {
        platform::HttpRequest request;
        request.url = url;
        request.user_agent = "glideslope (+https://github.com/GavinMGlynn/glideslope)";
        request.max_body = std::uint64_t{256} << 20;
        request.abandon = given_up_when;
        return platform::http_get(request);
    };
}

RangeFetch http_range_fetch() {
    return [](const std::string& url, const Headers& headers) {
        platform::HttpRequest request;
        request.url = url;
        request.user_agent = "glideslope (+https://github.com/GavinMGlynn/glideslope)";
        request.headers = headers;
        request.max_body = std::uint64_t{256} << 20;
        request.abandon = given_up_when;
        return platform::http_get(request);
    };
}

std::filesystem::path fetch_pinned(const std::filesystem::path& cache,
                                   const std::string& name, const std::string& url,
                                   const std::string& sha256, const Fetch& fetch) {
    const std::filesystem::path path = cache / name;
    if (there(path)) {
        const Pinned found = read_pinned(path, sha256);
        if (found.whole) {
            return path;
        }
        // Cut short, or damaged: taken away and fetched again - unless
        // another has put a file in its place since, which is left there.
        if (found.read) {
            taken_away(path, found.read);
        }
    }
    const platform::HttpResponse r = get(fetch, url);
    const std::string got = sha256_hex(r.body);
    if (got != sha256) {
        throw DemError(url + " arrived with SHA-256 " + got + ", not the pinned " +
                       sha256);
    }
    put_in_place(path, r.body);
    return path;
}

std::filesystem::path fetch_pinned(const std::filesystem::path& cache,
                                   const std::string& name,
                                   const std::vector<std::string>& urls,
                                   const std::string& sha256, const Fetch& fetch) {
    if (urls.empty()) {
        throw DemError(name + " has no source to fetch it from");
    }
    // **More than one source**: SourceForge, the geoid's own home, went into
    // "Disaster Recovery mode" on 2026-10-01 and served an 859-byte page in
    // place of every file, which reddened the tree. Each source is checked
    // against the one pin, so a second source can only ever give the same
    // bytes.
    std::string passed_over;
    for (const std::string& url : urls) {
        try {
            return fetch_pinned(cache, name, url, sha256, fetch);
        } catch (const DemError& e) {
            passed_over += "\n  " + url + ": " + e.what();
        }
    }
    throw DemError("no source served " + name + " with the pinned SHA-256 " + sha256 +
                   ":" + passed_over);
}

bool dem_source_allowed(const std::string& source) {
    for (const char* scheme : {"http://", "https://"}) {
        for (const char* host : {"127.0.0.1", "[::1]", "localhost"}) {
            const std::string start = std::string(scheme) + host;
            if (source.rfind(start, 0) != 0) {
                continue;
            }
            if (source.size() == start.size()) {
                return true;
            }
            // A port: a colon and one to five digits, and nothing after.
            const std::string rest = source.substr(start.size());
            if (rest.size() < 2 || rest.size() > 6 || rest[0] != ':') {
                return false;
            }
            return std::all_of(rest.begin() + 1, rest.end(), [](char c) {
                return std::isdigit(static_cast<unsigned char>(c)) != 0;
            });
        }
    }
    return false;
}

std::string dem_fetched_from(const std::string& url) {
    const std::string instead = platform::dem_source();
    if (instead.empty()) {
        return url;
    }
    // **The loopback only**, over http or https: the tiles are the collision
    // ground, and a stand-in is trusted for the ETag it sends with them.
    if (!dem_source_allowed(instead)) {
        throw DemError("GLIDESLOPE_DEM_SOURCE is \"" + instead +
                       "\": it must be http:// or https:// to 127.0.0.1, [::1] or "
                       "localhost, with a port or without");
    }
    // The bucket's scheme and host, up to the path's first '/'.
    const std::size_t host_from = url.find("://");
    const std::size_t path_from =
        host_from == std::string::npos ? std::string::npos : url.find('/', host_from + 3);
    if (path_from == std::string::npos) {
        throw DemError(url + " has no path to ask " + instead + " for");
    }
    return instead + url.substr(path_from);
}

DownloadedTiles::DownloadedTiles(std::filesystem::path cache, Fetch fetch)
    : cache_(std::move(cache)), fetch_(std::move(fetch)) {}

std::shared_ptr<const ByteSource> DownloadedTiles::open(DemDataset dataset,
                                                        DemCell cell) {
    return fetched(dataset, dem_tile_name(dataset, cell),
                   dem_fetched_from(dem_tile_url(dataset, cell)));
}

std::shared_ptr<const ByteSource> DownloadedTiles::open_water_mask(DemDataset dataset,
                                                                   DemCell cell) {
    return fetched(dataset, dem_water_mask_name(dataset, cell),
                   dem_fetched_from(dem_water_mask_url(dataset, cell)));
}

bool DownloadedTiles::take_away(DemDataset dataset, DemCell cell,
                                const std::optional<FileIdentity>& read) {
    taken_away(path_of(dataset, dem_tile_name(dataset, cell)), read);
    return true;
}

bool DownloadedTiles::take_away_water_mask(DemDataset dataset, DemCell cell,
                                           const std::optional<FileIdentity>& read) {
    taken_away(path_of(dataset, dem_water_mask_name(dataset, cell)), read);
    return true;
}

bool DownloadedTiles::cached(DemDataset dataset, DemCell cell) const {
    return there(path_of(dataset, dem_tile_name(dataset, cell)));
}

bool DownloadedTiles::water_mask_cached(DemDataset dataset, DemCell cell) const {
    return there(path_of(dataset, dem_water_mask_name(dataset, cell)));
}

std::shared_ptr<const ByteSource>
DownloadedTiles::open_cached_water_mask(DemDataset dataset, DemCell cell) const {
    const std::filesystem::path path =
        path_of(dataset, dem_water_mask_name(dataset, cell));
    if (!there(path)) {
        throw DemError(path.string() + " is not in the cache");
    }
    try {
        return std::make_shared<FileSource>(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

std::shared_ptr<const ByteSource> DownloadedTiles::open_cached(DemDataset dataset,
                                                               DemCell cell) const {
    const std::filesystem::path path = path_of(dataset, dem_tile_name(dataset, cell));
    if (!there(path)) {
        throw DemError(path.string() + " is not in the cache");
    }
    try {
        return std::make_shared<FileSource>(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

namespace {
std::atomic<int> tiles_ahead_alive{0};
} // namespace

int TilesAhead::alive() {
    return tiles_ahead_alive.load();
}

TilesAhead::TilesAhead(DemCoverage coverage, std::filesystem::path cache, Fetch fetch,
                       Clock now)
    : coverage_(std::move(coverage)), now_(std::move(now)), look_(cache, fetch), tiles_(std::move(cache), std::move(fetch)),
      thread_([this] { fetch_loop(); }) {
    ++tiles_ahead_alive;
}

TilesAhead::~TilesAhead() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    give_up_ = true;
    wake_.notify_all();
    thread_.join();
    --tiles_ahead_alive;
}

int TilesAhead::fetched() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return fetched_;
}

int TilesAhead::failed() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return failed_;
}

int TilesAhead::water_fetched() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return water_fetched_;
}

int TilesAhead::water_failed() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return water_failed_;
}

int TilesAhead::waiting() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    int heights = 0;
    for (const auto& [key, pending] : pending_) {
        heights += std::get<2>(key) ? 0 : 1;
    }
    return heights;
}

double TilesAhead::fetching_s() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return fetching_s_;
}

bool TilesAhead::cell_had(DemCell cell) {
    const std::pair<int, int> key{cell.latitude, cell.longitude};
    if (had_.contains(key)) {
        return true;
    }
    // **Being fetched, or failed within the minute, it is not looked for**:
    // a look is a file's being there or not, and the lift asks of every
    // corner about every aircraft at every step.
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (not_yet({cell.latitude, cell.longitude, false})) {
            return false;
        }
    }
    const DemDataset dataset = coverage_.at(cell);
    if (dataset == DemDataset::none || look_.cached(dataset, cell)) {
        had_[key] = true;
        return true;
    }
    ask(cell);
    return false;
}

bool TilesAhead::not_yet(const Key& key) const {
    if (pending_.contains(key)) {
        return true;
    }
    const auto failed = failed_at_.find(key);
    return failed != failed_at_.end() && now_() - failed->second < std::chrono::minutes(1);
}

void TilesAhead::ask(DemCell cell, bool water) {
    const Key key{cell.latitude, cell.longitude, water};
    const std::lock_guard<std::mutex> lock(mutex_);
    if (not_yet(key)) {
        return;
    }
    pending_[key] = true;
    asked_.push_back({cell, water});
    wake_.notify_one();
}

std::shared_ptr<const ByteSource> TilesAhead::open(DemDataset dataset, DemCell cell) {
    return look_.open_cached(dataset, cell);
}

std::shared_ptr<const ByteSource> TilesAhead::open_water_mask(DemDataset dataset,
                                                              DemCell cell) {
    return look_.open_cached_water_mask(dataset, cell);
}

bool TilesAhead::take_away_water_mask(DemDataset dataset, DemCell cell,
                                      const std::optional<FileIdentity>& read) {
    look_.take_away_water_mask(dataset, cell, read);
    water_had_.erase({cell.latitude, cell.longitude});
    ask(cell, true);
    return false;
}

bool TilesAhead::water_had(double latitude_deg, double longitude_deg) {
    // The cells about the place, as had() asks of them: within half a sample
    // of a cell's edge the Dem reads the next cell's mask.
    constexpr double margin = 0.01;
    bool all = true;
    for (const double lat : {latitude_deg - margin, latitude_deg + margin}) {
        for (const double lon : {longitude_deg - margin, longitude_deg + margin}) {
            DemCell cell;
            cell.latitude = static_cast<int>(std::clamp(std::floor(lat), -90.0, 89.0));
            double wrapped = std::fmod(lon + 180.0, 360.0);
            if (wrapped < 0.0) {
                wrapped += 360.0;
            }
            cell.longitude = static_cast<int>(std::floor(wrapped)) - 180;
            all = cell_water_had(cell) && all;
        }
    }
    return all;
}

bool TilesAhead::cell_water_had(DemCell cell) {
    const std::pair<int, int> key{cell.latitude, cell.longitude};
    if (water_had_.contains(key)) {
        return true;
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (not_yet({cell.latitude, cell.longitude, true})) {
            return false;
        }
    }
    const DemDataset dataset = coverage_.at(cell);
    if (dataset == DemDataset::none || look_.water_mask_cached(dataset, cell)) {
        water_had_[key] = true;
        return true;
    }
    ask(cell, true);
    return false;
}

bool TilesAhead::take_away(DemDataset dataset, DemCell cell,
                           const std::optional<FileIdentity>& read) {
    look_.take_away(dataset, cell, read);
    had_.erase({cell.latitude, cell.longitude});
    ask(cell, false);
    // Not had anew now: the Dem's query fails, and the tile comes later.
    return false;
}

bool TilesAhead::had(double latitude_deg, double longitude_deg) {
    constexpr double margin = 0.01;
    bool all = true;
    for (const double lat : {latitude_deg - margin, latitude_deg + margin}) {
        for (const double lon : {longitude_deg - margin, longitude_deg + margin}) {
            DemCell cell;
            cell.latitude = static_cast<int>(std::clamp(std::floor(lat), -90.0, 89.0));
            double wrapped = std::fmod(lon + 180.0, 360.0);
            if (wrapped < 0.0) {
                wrapped += 360.0;
            }
            cell.longitude = static_cast<int>(std::floor(wrapped)) - 180;
            all = cell_had(cell) && all;
        }
    }
    return all;
}

void TilesAhead::fetch_loop() {
    const FetchesGivenUp given_up(give_up_);
    for (;;) {
        Asked asked;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [this] { return stop_ || !asked_.empty(); });
            if (stop_) {
                return;
            }
            asked = asked_.front();
            asked_.pop_front();
        }
        const DemCell cell = asked.cell;
        bool ok = false;
        const auto began = std::chrono::steady_clock::now();
        try {
            if (asked.water) {
                tiles_.open_water_mask(coverage_.at(cell), cell);
            } else {
                tiles_.open(coverage_.at(cell), cell);
            }
            ok = true;
        } catch (const std::exception&) {
            ok = false;
        }
        const double took_s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        const std::lock_guard<std::mutex> lock(mutex_);
        const Key key{cell.latitude, cell.longitude, asked.water};
        pending_.erase(key);
        if (asked.water) {
            ++(ok ? water_fetched_ : water_failed_);
        } else {
            fetching_s_ += took_s;
            ++(ok ? fetched_ : failed_);
        }
        if (!ok) {
            failed_at_[key] = now_();
        }
    }
}

std::filesystem::path DownloadedTiles::path_of(DemDataset dataset,
                                               const std::string& name) const {
    return dem_dataset_dir(cache_, dataset) / (name + ".tif");
}

std::shared_ptr<const ByteSource> DownloadedTiles::fetched(DemDataset dataset,
                                                           const std::string& name,
                                                           const std::string& url) {
    const std::filesystem::path path = path_of(dataset, name);
    if (!there(path)) {
        const platform::HttpResponse r = get(fetch_, url);
        check_whole(url, r);
        put_in_place(path, r.body);
        ++downloads_;
    }
    try {
        return std::make_shared<FileSource>(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

namespace {

// The first line of a kept header, before its ETag, size and bytes.
constexpr std::string_view ranged_header_magic = "glideslope DEM header";

// What a Content-Range of "bytes FIRST-LAST/SIZE" says, if it says that.
struct ContentRange {
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    std::uint64_t size = 0;
};

// A whole number at the start of `text`, and the text after it.
std::optional<std::uint64_t> leading_number(std::string_view& text) {
    std::uint64_t value = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc() || end == text.data()) {
        return std::nullopt;
    }
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    return value;
}

std::optional<ContentRange> content_range(const platform::HttpResponse& r) {
    const auto found = r.headers.find("content-range");
    if (found == r.headers.end()) {
        return std::nullopt;
    }
    std::string_view text = found->second;
    constexpr std::string_view unit = "bytes ";
    if (!text.starts_with(unit)) {
        return std::nullopt;
    }
    text.remove_prefix(unit.size());
    const auto first = leading_number(text);
    if (!first || !text.starts_with('-')) {
        return std::nullopt;
    }
    text.remove_prefix(1);
    const auto last = leading_number(text);
    if (!last || !text.starts_with('/')) {
        return std::nullopt;
    }
    text.remove_prefix(1);
    const auto size = leading_number(text);
    if (!size || !text.empty() || *last < *first || *last >= *size) {
        return std::nullopt;
    }
    return ContentRange{*first, *last, *size};
}

std::string range_header(std::uint64_t first, std::uint64_t last) {
    return "bytes=" + std::to_string(first) + "-" + std::to_string(last);
}

platform::HttpResponse get_range(const RangeFetch& fetch, const std::string& url,
                                 const Headers& headers) {
    try {
        return fetch_with_retries(
            [&fetch, &headers](const std::string& u) { return fetch(u, headers); },
            url);
    } catch (const platform::HttpError& e) {
        throw DemError(std::string("could not download: ") + e.what());
    }
}

std::shared_ptr<const ByteSource> file_source(const std::filesystem::path& path) {
    try {
        return std::make_shared<FileSource>(path);
    } catch (const ByteSourceError& e) {
        throw DemError(e.what());
    }
}

// A tile's bytes: its first ones kept, and every other range read fetched -
// asked of the one object the first came from - and kept, under its ETag.
class RangedSource : public ByteSource {
public:
    RangedSource(std::filesystem::path directory, std::string url, std::string etag,
                 std::uint64_t size, std::vector<std::uint8_t> header, RangeFetch fetch,
                 std::shared_ptr<RangedTiles::Fetched> fetched)
        : directory_(std::move(directory)), url_(std::move(url)),
          etag_(std::move(etag)), size_(size), header_(std::move(header)),
          fetch_(std::move(fetch)), fetched_(std::move(fetched)) {}

    std::uint64_t size() const override {
        return size_;
    }

    std::optional<std::string> version() const override {
        return etag_;
    }

    // A read the bucket cannot answer as it answered the header is a
    // ByteSourceError - which the Dem takes for a file damaged, and has
    // anew; one that fails to be fetched at all is a DemError, as a whole
    // tile's is.
    void read(std::uint64_t offset, std::span<std::uint8_t> out) const override {
        if (offset > size_ || out.size() > size_ - offset) {
            throw ByteSourceError(url_ + ": a read past its end, of " +
                                  std::to_string(out.size()) + " bytes at " +
                                  std::to_string(offset));
        }
        if (out.empty()) {
            return;
        }
        if (offset + out.size() <= header_.size()) {
            std::copy_n(header_.begin() + static_cast<std::ptrdiff_t>(offset),
                        out.size(), out.begin());
            return;
        }
        const std::uint64_t last = offset + out.size() - 1;
        const std::filesystem::path path =
            directory_ / (etag_ + "-" + std::to_string(offset) + "-" +
                          std::to_string(out.size()) + ".bin");
        const std::lock_guard lock(mutex_);
        if (there(path)) {
            const FileSource kept(path);
            if (kept.size() == out.size()) {
                kept.read(0, out);
                return;
            }
            // Not what was asked for: never written so here; taken away.
            taken_away(path, kept.identity());
        }
        const platform::HttpResponse r = get_range(
            fetch_, url_,
            {{"Range", range_header(offset, last)}, {"If-Match", "\"" + etag_ + "\""}});
        if (r.status == 412) {
            throw ByteSourceError(url_ +
                                  " is no longer the file its header came from, "
                                  "whose ETag was " +
                                  etag_);
        }
        if (r.status != 206) {
            throw DemError("could not download " + url_ + " " +
                           range_header(offset, last) + ": status " +
                           std::to_string(r.status));
        }
        const std::optional<ContentRange> range = content_range(r);
        const auto etag = r.headers.find("etag");
        if (!range || range->first != offset || range->last != last ||
            range->size != size_ || r.body.size() != out.size() ||
            etag == r.headers.end() || etag_of(url_, r) != etag_) {
            throw ByteSourceError(url_ + " answered " + range_header(offset, last) +
                                  " with other bytes than asked for");
        }
        ++fetched_->ranges;
        fetched_->bytes += r.body.size();
        put_in_place(path, r.body);
        std::copy(r.body.begin(), r.body.end(), out.begin());
    }

private:
    std::filesystem::path directory_;
    std::string url_;
    std::string etag_;
    std::uint64_t size_;
    std::vector<std::uint8_t> header_;
    RangeFetch fetch_;
    std::shared_ptr<RangedTiles::Fetched> fetched_;
    mutable std::mutex mutex_;
};

// A kept header's ETag, size and bytes, or nothing if it is not one.
std::optional<std::tuple<std::string, std::uint64_t, std::vector<std::uint8_t>>>
kept_header(const std::filesystem::path& path) {
    const FileSource file(path);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file.size()));
    file.read(0, bytes);
    // Three lines, then the bytes.
    std::size_t at = 0;
    std::array<std::string, 3> lines;
    for (std::string& line : lines) {
        const auto end = std::find(bytes.begin() + static_cast<std::ptrdiff_t>(at),
                                   bytes.end(), std::uint8_t{'\n'});
        if (end == bytes.end()) {
            return std::nullopt;
        }
        line.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), end);
        at = static_cast<std::size_t>(end - bytes.begin()) + 1;
    }
    std::string_view size_text = lines[2];
    const std::optional<std::uint64_t> read_size = leading_number(size_text);
    if (lines[0] != ranged_header_magic || lines[1].empty() || !read_size ||
        !size_text.empty()) {
        return std::nullopt;
    }
    const std::uint64_t size = *read_size;
    std::vector<std::uint8_t> header(bytes.begin() + static_cast<std::ptrdiff_t>(at),
                                     bytes.end());
    if (header.empty() || header.size() >= size) {
        return std::nullopt;
    }
    return std::tuple{lines[1], size, std::move(header)};
}

} // namespace

RangedTiles::RangedTiles(std::filesystem::path cache, RangeFetch fetch,
                         std::uint64_t header_bytes)
    : cache_(std::move(cache)), fetch_(std::move(fetch)), header_bytes_(header_bytes),
      whole_(cache_, [fetch = fetch_](
                         const std::string& url) { return fetch(url, Headers{}); }),
      fetched_(std::make_shared<Fetched>()) {}

std::shared_ptr<const ByteSource> RangedTiles::open(DemDataset dataset, DemCell cell) {
    const std::string name = dem_tile_name(dataset, cell);
    const std::filesystem::path whole =
        dem_dataset_dir(cache_, dataset) / (name + ".tif");
    if (there(whole)) {
        return file_source(whole);
    }
    const std::string url = dem_fetched_from(dem_tile_url(dataset, cell));
    const std::filesystem::path directory =
        cache_ / (dem_dataset_dir(cache_, dataset).filename().string() + "-blocks") /
        name;
    const std::filesystem::path header_path = directory / "header.bin";
    if (there(header_path)) {
        std::optional<FileIdentity> read;
        try {
            const FileSource file(header_path);
            read = file.identity();
            if (auto kept = kept_header(header_path)) {
                auto& [etag, size, header] = *kept;
                return std::make_shared<RangedSource>(
                    directory, url, etag, size, std::move(header), fetch_, fetched_);
            }
        } catch (const ByteSourceError&) {
            // Unreadable: had anew below.
        }
        taken_away(header_path, read);
    }
    const platform::HttpResponse r =
        get_range(fetch_, url, {{"Range", range_header(0, header_bytes_ - 1)}});
    if (r.status == 200) {
        // The whole file, range or not: kept whole, as a download is.
        check_whole(url, r);
        put_in_place(whole, r.body);
        return file_source(whole);
    }
    if (r.status != 206) {
        throw DemError("could not download " + url + " " +
                       range_header(0, header_bytes_ - 1) + ": status " +
                       std::to_string(r.status));
    }
    const std::optional<ContentRange> range = content_range(r);
    if (!range || range->first != 0 || range->last + 1 != r.body.size() ||
        r.body.size() > header_bytes_) {
        throw DemError(url + " answered " + range_header(0, header_bytes_ - 1) +
                       " with other bytes than asked for");
    }
    const std::string etag = etag_of(url, r);
    ++fetched_->ranges;
    fetched_->bytes += r.body.size();
    if (r.body.size() == range->size) {
        // The file is no longer than its header: it is all here, and checked
        // whole.
        check_whole(url, r);
        put_in_place(whole, r.body);
        return file_source(whole);
    }
    std::vector<std::uint8_t> kept;
    const std::string lines = std::string(ranged_header_magic) + "\n" + etag + "\n" +
                              std::to_string(range->size) + "\n";
    kept.assign(lines.begin(), lines.end());
    kept.insert(kept.end(), r.body.begin(), r.body.end());
    put_in_place(header_path, kept);
    // What is kept now, which another may have put there first: the same
    // file's, or another version's whose blocks are its own.
    if (auto again = kept_header(header_path)) {
        auto& [kept_etag, size, header] = *again;
        return std::make_shared<RangedSource>(directory, url, kept_etag, size,
                                              std::move(header), fetch_, fetched_);
    }
    throw DemError(header_path.string() + " is not a header kept as it was written");
}

std::shared_ptr<const ByteSource> RangedTiles::open_water_mask(DemDataset dataset,
                                                               DemCell cell) {
    return whole_.open_water_mask(dataset, cell);
}

bool RangedTiles::take_away(DemDataset dataset, DemCell cell,
                            const std::optional<FileIdentity>& read) {
    const std::string name = dem_tile_name(dataset, cell);
    if (read) {
        // The whole file was what was read.
        taken_away(dem_dataset_dir(cache_, dataset) / (name + ".tif"), read);
        return true;
    }
    const std::filesystem::path directory =
        cache_ / (dem_dataset_dir(cache_, dataset).filename().string() + "-blocks") /
        name;
    std::error_code error;
    std::vector<std::filesystem::path> kept;
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (entry.path().extension() == ".bin") {
            kept.push_back(entry.path());
        }
    }
    // The header first: nothing is read under its ETag once it is gone.
    std::stable_partition(kept.begin(), kept.end(), [](const std::filesystem::path& p) {
        return p.filename() == "header.bin";
    });
    for (const std::filesystem::path& path : kept) {
        taken_away(path, std::nullopt);
    }
    return true;
}

bool RangedTiles::take_away_water_mask(DemDataset dataset, DemCell cell,
                                       const std::optional<FileIdentity>& read) {
    return whole_.take_away_water_mask(dataset, cell, read);
}

std::string runways_host() {
    const std::string instead = platform::runways_source();
    if (instead.empty()) {
        return "https://raw.githubusercontent.com";
    }
    // As a weather service's stand-in is allowed: https, or the loopback.
    if (!weather_service_allowed(instead)) {
        throw RunwayError("GLIDESLOPE_RUNWAYS_SOURCE is \"" + instead +
                          "\": it must be an https:// host, or http:// to 127.0.0.1 or "
                          "localhost");
    }
    return instead;
}

std::vector<RunwayEnd> world_runways(const std::filesystem::path& cache, const Fetch& fetch) {
    const std::filesystem::path path = fetch_pinned(
        cache, "ourairports-runways.csv",
        runways_host() +
            "/davidmegginson/ourairports-data/"
            "a46b8eb13173dc6351a7b6abaf34bd0ec9db48d0/runways.csv",
        "ae9a7661f230731cb4fef3a291991cd440f8a68593f41d773092798fc6ec9a8c", fetch);
    // Read as a DEM tile is (world/byte_source.hpp): on Windows a file
    // fetched into place by another process's rename is still readable while
    // the rename holds it, which a plain stream is not.
    std::string text;
    try {
        const FileSource file(path);
        text.resize(static_cast<std::size_t>(file.size()));
        file.read(0, std::span<std::uint8_t>(reinterpret_cast<std::uint8_t*>(text.data()),
                                             text.size()));
    } catch (const ByteSourceError& e) {
        throw RunwayError(std::string("cannot read the runways: ") + e.what());
    }
    return read_runways(text);
}

PinnedFile egm2008_geoid_file() {
    return {"egm2008-5.zip",
            {// deck.gl's data repository holds GeographicLib's zip byte for
             // byte, committed once in 2020; pinned here by that commit.
             "https://raw.githubusercontent.com/visgl/deck.gl-data/"
             "f0b91db87bec5db75736e62cc4ab94c88072ea55/egm/egm2008-5.zip",
             "https://sourceforge.net/projects/geographiclib/files/geoids-distrib/"
             "egm2008-5.zip/download"},
            "408f05e0c04a9f2e17b9ea2d27123f936e9dea60128bb3411a272f8ddbe318dd"};
}

Geoid egm2008_geoid(const std::filesystem::path& cache, const Fetch& fetch) {
    const PinnedFile file = egm2008_geoid_file();
    const std::filesystem::path path =
        fetch_pinned(cache, file.name, file.urls, file.sha256, fetch);
    try {
        return load_geoid_zip(FileSource(path));
    } catch (const std::exception& e) {
        throw DemError(path.string() + ": " + e.what());
    }
}

} // namespace glideslope::world
