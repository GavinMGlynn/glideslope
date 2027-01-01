#pragma once

// Data fetched once and kept: DEM tiles and the geoid grid, in the cache
// directory, each checked as it arrives and written into place only whole.

#include "platform/http.hpp"
#include "world/dem.hpp"
#include "world/runways.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::world {

using Fetch = std::function<platform::HttpResponse(const std::string& url)>;

// **A weather service that did not answer**: nothing answered at all, or
// the service answered a server error (5xx), or turned the request away for
// now (429), to every one of its retries, or
// a 200 plainly not JSON to every one of its tries (answered_json). The
// weather is live and somebody else's, so this is the one failure a flight's
// caller may take for "there is no weather to be had". An answer that refuses
// the request (any other 4xx), or JSON that is not the answer, is not this: it is a
// fault of the request or of the reading, and is thrown as DemError or the
// parse's error.
struct ServiceUnavailable : DemError {
    using DemError::DemError;
};

// **A weather service's scheme and host**: `own`, such as
// "https://aviationweather.gov", unless platform::weather_service() names
// another for a test. Throws std::runtime_error if it names one that
// weather_service_allowed refuses.
std::string weather_host(const std::string& own);

// **Where the weather may be asked instead**: an `https://` host, with a port
// or without, or `http://127.0.0.1` or `http://localhost`, with a port or
// without - the loopback, for a stub a test runs. Nothing else: weather asked
// over plain HTTP of another machine could be read and changed on the way.
bool weather_service_allowed(const std::string& service);

// **Where a DEM tile's URL is fetched from**: the bucket's own, or the same
// path on platform::dem_source() when a test names one. Throws DemError if it
// names one dem_source_allowed refuses.
std::string dem_fetched_from(const std::string& url);

// **Where DEM tiles may be asked instead of the bucket**: http:// or https://
// to 127.0.0.1, [::1] or localhost, with a port or without - a stand-in a test
// runs, and nothing else. A tile from it must arrive with its MD5 as a plain
// ETag (DownloadedTiles), which the bucket's own multipart uploads need not.
bool dem_source_allowed(const std::string& source);

// A GET through the platform's HTTP client, with a body limit to suit a DEM
// tile, given up as a FetchesGivenUp on its thread says.
Fetch http_fetch();

// Request headers, name and value.
using Headers = std::vector<std::pair<std::string, std::string>>;

// A GET with headers of its own - a Range, an If-Match - as Fetch is without.
using RangeFetch = std::function<platform::HttpResponse(const std::string& url,
                                                        const Headers& headers)>;

// http_fetch's GET, with the headers given.
RangeFetch http_range_fetch();

// What a Content-Range of "bytes FIRST-LAST/SIZE" says, if it says that.
struct ContentRange {
    std::uint64_t first = 0;
    std::uint64_t last = 0;
    std::uint64_t size = 0;
};
std::optional<ContentRange> content_range(const platform::HttpResponse& r);

// "bytes=FIRST-LAST", the Range header asking for those bytes.
std::string range_header(std::uint64_t first, std::uint64_t last);

// `fetch(url, headers)` through fetch_with_retries; a transfer that fails
// past its tries is a DemError, "could not download: " and why.
platform::HttpResponse get_range(const RangeFetch& fetch, const std::string& url,
                                 const Headers& headers);

// How a wait between tries is waited: wait_before_trying_again (which a
// FetchesGivenUp on this thread ends at once) unless a test counts the waits
// instead.
using Sleep = std::function<void(std::chrono::milliseconds)>;

// **The longest a Retry-After is waited**, however long it asks for.
inline constexpr std::chrono::milliseconds retry_after_limit{10000};

// **Fetches on this thread given up once `flag` rises**, for as long as this
// lives: every request http_fetch makes carries the flag as its
// HttpRequest::abandon, and every wait between tries (wait_before_trying_again)
// ends at once, throwing FetchGivenUp. A fetch nothing will wait for must not
// hold up the end of what asked for it - a program quit while the weather
// service answered 503 sat through every retry, about 80 s, before it could
// end. The latest made on a thread is the one heeded; the flag must outlive
// it.
class FetchesGivenUp {
public:
    explicit FetchesGivenUp(const std::atomic<bool>& flag);
    // Hands the thread back to the FetchesGivenUp this one replaced, if any.
    ~FetchesGivenUp();
    FetchesGivenUp(const FetchesGivenUp&) = delete;
    FetchesGivenUp& operator=(const FetchesGivenUp&) = delete;

private:
    // The flag of the one this replaced on the thread, handed back when this
    // is let go.
    const std::atomic<bool>* before_;
};

// What a fetch given up throws. Not an HttpError, so no retry takes it for a
// transfer that failed and tries again.
struct FetchGivenUp : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// **How soon a wait sees its fetch given up**: it sleeps in slices this long.
inline constexpr std::chrono::milliseconds given_up_slice{10};

// Waits `wait`, or throws FetchGivenUp as soon as a FetchesGivenUp on this
// thread says to - before waiting, or within given_up_slice of it saying so
// in the middle. `waiting`, for a test, is called once the wait has seen
// that it is not given up yet, and before it first sleeps.
void wait_before_trying_again(std::chrono::milliseconds wait,
                              const std::function<void()>& waiting = {});

// `fetch(url)`, tried again when the server fails - a 5xx status, or a 200
// with nothing in it, which nothing fetched here ever is - or turns the
// request away for now (429, Too Many Requests), or nothing answers,
// `attempts` times in all, waiting `wait` before the second try and twice as
// long before each after. Services have bad minutes: aviationweather.gov
// answers 504 now and then, and one of the weather services once answered an
// empty 200 in CI. Networks have bad seconds too: a macOS runner could not
// resolve api.open-meteo.com for longer than the 6 s three tries spanned, so
// five tries span 30 s. What comes back last is returned, or what it threw
// thrown; any other status is returned at once.
//
// **A 429 is waited out as it asks**: Open-Meteo turned CI's parallel weather
// tests away with it on 2026-09-27. Its Retry-After, in seconds, is the wait
// before the next try; one without a Retry-After in seconds (none, a date, or
// not a number) waits the backoff a server error does. Either way a wait after
// a 429 is never more than retry_after_limit, so five tries all turned away
// wait 40 s at most. (A wait after a server error or no answer is the backoff
// alone, uncapped, as before.) The doubling goes on either way. **A real
// Retry-After overrides a shortened `wait`**: a test that passes 0 still waits
// what a service's 429 asks, up to the limit.
platform::HttpResponse
fetch_with_retries(const Fetch& fetch, const std::string& url, int attempts = 5,
                   std::chrono::milliseconds wait = std::chrono::milliseconds(2000),
                   const Sleep& sleep = {});

// **How many times an answer that does not parse is fetched again** - each
// through fetch_with_retries - before it is taken for a download that failed.
inline constexpr int parse_attempts = 3;
// And how long before the first retry, twice that before the next.
inline constexpr std::chrono::milliseconds parse_wait{1000};

// **Whether a weather service's 200 is JSON**, for the `attempt`-th fetch
// of `url`: true if it parses; false, after waiting parse_wait times the
// attempt, if it does not and another fetch is due. On the last of
// parse_attempts: ServiceUnavailable if the body is plainly not JSON - empty,
// or beginning with anything but "{" or "[", as a page of HTML does - and
// DemError, without "could not download", if it began as JSON and did not
// parse. aviationweather.gov and Open-Meteo serve nothing but JSON, and each
// has, now and then, answered a 200 whose body was not on every try: in CI on
// 2026-09-26, Open-Meteo, empty. That is the service not answering, live and
// somebody else's. What begins as JSON and does not parse could be our
// parser's fault, and a parser that broke must fail the weather tests, not
// skip them for good. JSON that is not the answer asked for is ours too, and
// is the caller's to throw.
bool answered_json(std::string_view text, const std::string& url, int attempt);

// **`bytes` written to `path` whole, unless a file is there already**: true if
// they were put there, false if one was there and is left as it is. Written
// beside its final name and moved into place, so a download cut short never
// leaves a file that looks whole.
//
// **Two at once fetch the same file.** Tests run in parallel, and a flight
// and the terrain fetch the same tiles, so the name written to first is this
// writer's alone - no two share a half-written file - and the move into place
// does not replace (move_into_place_unless_there): what is there is what was
// asked for, pinned by its hash or checked against its ETag. And on Windows a
// replaced file that anybody still has open is delete-pending, and its name
// refuses every reader until the last handle closes: CI saw `exists: Access
// is denied` of a DEM tile. Only a POSIX filesystem with neither hard links
// nor an exclusive rename is replaced on, where replacing is harmless.
// Throws DemError if the file cannot be written or moved, or this writer's
// own temporary file cannot be removed.
bool put_in_place(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes);

// A file pinned by SHA-256, from the cache or else fetched into it. **One in
// the cache is read whole and checked against the pin** each time it is
// asked for - about 0.1 s for the geoid's 17 MB - and one that is not what
// was pinned, cut short or damaged, is taken away and fetched again. Throws
// DemError if it cannot be had, or arrives as anything but what was pinned.
std::filesystem::path fetch_pinned(const std::filesystem::path& cache,
                                   const std::string& name, const std::string& url,
                                   const std::string& sha256, const Fetch& fetch);

// **The same, from the first of several sources that serves the pinned
// file**, tried in order: one that cannot be reached, answers with an error,
// or serves anything but the pinned bytes - an interstitial page, a different
// file - is passed over for the next. Nothing but the pinned file is ever
// kept. Throws DemError naming every source and why each was passed over if
// none serves it, or if `urls` is empty.
std::filesystem::path fetch_pinned(const std::filesystem::path& cache,
                                   const std::string& name,
                                   const std::vector<std::string>& urls,
                                   const std::string& sha256, const Fetch& fetch);

// A file pinned by SHA-256 and where it is fetched from, in the order tried.
struct PinnedFile {
    std::string name;
    std::vector<std::string> urls;
    std::string sha256;
};

// DEM tiles and their water body masks from the cache, fetched from the
// public buckets into it when they are not there yet. A file is checked
// against the MD5 the bucket gives as its ETag before it is kept; one that
// arrives different, or not at all, is not kept, and the query that wanted it
// fails with the reason. **One in the cache that cannot be read whole** - cut
// short, or damaged - the Dem finds as it reads it and takes away
// (DemTiles::take_away), and the file is fetched again.
class DownloadedTiles : public DemTiles {
public:
    DownloadedTiles(std::filesystem::path cache, Fetch fetch);

    std::shared_ptr<const ByteSource> open(DemDataset dataset, DemCell cell) override;
    std::shared_ptr<const ByteSource> open_water_mask(DemDataset dataset,
                                                      DemCell cell) override;

    // The tile's file taken out of the cache, so the next open fetches it
    // again: always true. Throws DemError if it is there and cannot be moved.
    bool take_away(DemDataset dataset, DemCell cell,
                   const std::optional<FileIdentity>& read) override;
    bool take_away_water_mask(DemDataset dataset, DemCell cell,
                              const std::optional<FileIdentity>& read) override;

    // Files fetched, rather than found in the cache, since construction.
    int downloads() const {
        return downloads_;
    }

    // Whether the tile is in the cache now: what open would not fetch.
    bool cached(DemDataset dataset, DemCell cell) const;
    // The tile from the cache, never fetched; DemError if it is not there.
    std::shared_ptr<const ByteSource> open_cached(DemDataset dataset, DemCell cell) const;
    // The same of its water body mask.
    bool water_mask_cached(DemDataset dataset, DemCell cell) const;
    std::shared_ptr<const ByteSource> open_cached_water_mask(DemDataset dataset,
                                                             DemCell cell) const;

private:
    std::filesystem::path path_of(DemDataset dataset, const std::string& name) const;
    std::shared_ptr<const ByteSource> fetched(DemDataset dataset, const std::string& name,
                                              const std::string& url);

    std::filesystem::path cache_;
    Fetch fetch_;
    int downloads_ = 0;
};

// **DEM tiles read a block at a time**, fetching only the bytes read: what
// the client's terrain draws from, which needs few of each cell's blocks
// (docs/status/2026-12-05-the-client-fetches-only-the-dems-blocks.md). The
// bucket's tiles are Cloud-Optimised GeoTIFFs - every image's layout at the
// start of the file, then its blocks - and S3 answers byte ranges.
//
// **A tile whole in the cache is read from there**, as DownloadedTiles
// keeps it; and so is a water body mask, always fetched whole. Otherwise the
// tile's first `header_bytes` are fetched and kept beside the dataset's
// directory (`copernicus-dem-30m-blocks/<tile name>/`) with the ETag and size
// the bucket answered them with, and every read past them is fetched as the
// range it is - a block, for the Dem - and kept there under that ETag.
//
// **What holds the bytes to the file the server reads whole**: every range
// after the first is asked with If-Match on the first's ETag, so all of a
// tile's bytes are of the one object - the one whose MD5, the ETag, a whole
// download checks - and S3 answers 412 if it has changed, when the tile's
// kept bytes are taken away and it is had anew. Each answer must be 206 with
// the ETag and the Content-Range asked for, the file's size as the first
// said, and the bytes asked. A block is not checked against a digest of its
// own - S3 gives none - beyond TLS and its decompressing to exactly its
// size. A bucket that answers a range with the whole file (200) has that
// file checked against its ETag and kept whole, as DownloadedTiles would.
//
// **The first range is a mebibyte**, not just the layout's 1.3 kB: a
// Copernicus COG's coarsest overview - one block, 0.2 to 0.6 MB - follows its
// layout, and that is all a coarse terrain tile reads of a cell. Each request
// costs about a second from here to the bucket whatever its size, and the
// terrain's are made one at a time: one per cell rather than two took a cold
// shot's DEM fetch from 59 s to the figure in the status file.
class RangedTiles : public DemTiles {
public:
    RangedTiles(std::filesystem::path cache, RangeFetch fetch,
                std::uint64_t header_bytes = std::uint64_t{1} << 20);

    std::shared_ptr<const ByteSource> open(DemDataset dataset, DemCell cell) override;
    std::shared_ptr<const ByteSource> open_water_mask(DemDataset dataset,
                                                      DemCell cell) override;

    // The tile's kept bytes taken away - its whole file, if that was what
    // was read, else every range kept of it - so the next open has it anew:
    // always true. Throws DemError if a file cannot be moved.
    bool take_away(DemDataset dataset, DemCell cell,
                   const std::optional<FileIdentity>& read) override;
    bool take_away_water_mask(DemDataset dataset, DemCell cell,
                              const std::optional<FileIdentity>& read) override;

    // Ranges fetched, and their bytes, since construction: headers and
    // blocks, not whole files.
    struct Fetched {
        std::atomic<int> ranges{0};
        std::atomic<std::uint64_t> bytes{0};
    };
    int ranges_fetched() const {
        return fetched_->ranges.load();
    }
    std::uint64_t bytes_fetched() const {
        return fetched_->bytes.load();
    }

private:
    std::filesystem::path cache_;
    RangeFetch fetch_;
    std::uint64_t header_bytes_;
    DownloadedTiles whole_;
    std::shared_ptr<Fetched> fetched_;
};

// **DEM tiles fetched ahead, never waited for**: what the ground's lift
// (world::GroundLift) reads its ground through, so that a step never waits
// on the network. A place is had when every cell within 0.01 degree of it -
// the cells its interpolation may read - has no tile or has its tile in the
// cache; one that is not is asked for, and fetched on a thread of its own
// into the cache, where the Dem then finds it. A fetch that failed is asked
// for again a minute after, by `now`; until it is answered, and for that
// minute, the cache is not looked in for it.
//
// **The tiles a Dem reads the air's ground from** (DemTiles), never
// fetched: a tile not in the cache is a DemError at once, and one the Dem
// finds damaged is taken out of the cache, forgotten as had, and asked for
// again on the fetching thread - the Dem's query fails, and the place it was
// for lifts nothing until the tile is had anew.
class TilesAhead : public DemTiles {
public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;
    TilesAhead(DemCoverage coverage, std::filesystem::path cache, Fetch fetch,
               Clock now = [] { return std::chrono::steady_clock::now(); });
    ~TilesAhead();
    TilesAhead(const TilesAhead&) = delete;
    TilesAhead& operator=(const TilesAhead&) = delete;

    // Whether the ground's height at a place can be read without fetching;
    // if not, its tiles are asked for.
    bool had(double latitude_deg, double longitude_deg);
    // **Whether the water body mask at a place can be read** without
    // fetching; if not, it is asked for, after any heights asked before it.
    // Where there is no tile it is had: the sea. A mask that cannot be
    // fetched fails apart from the heights, which are had without it.
    bool water_had(double latitude_deg, double longitude_deg);

    // Tiles fetched, and fetches that failed, so far; the water masks' apart.
    int fetched() const;
    int failed() const;
    int water_fetched() const;
    int water_failed() const;
    // Tiles asked for and not yet fetched or failed: being fetched, or
    // waiting their turn.
    int waiting() const;
    // **How long the fetches took**, on the machine's clock, in all: from
    // each tile's being taken up by the fetching thread to its arrival or
    // failure.
    double fetching_s() const;

    const DemCoverage& coverage() const { return coverage_; }

    // **How many are alive in this process**: made and not yet destroyed,
    // each with its fetching thread. A program checks it is none before it
    // ends (frontend/fetchers_left.hpp): a fetching thread still alive
    // at exit() outlives the TLS library's own exit-time cleanup, which on
    // OpenSSL 3.0 (Ubuntu 24.04) leaves that thread's state leaked.
    static int alive();

    // From the cache only (above).
    std::shared_ptr<const ByteSource> open(DemDataset dataset, DemCell cell) override;
    std::shared_ptr<const ByteSource> open_water_mask(DemDataset dataset,
                                                      DemCell cell) override;
    bool take_away(DemDataset dataset, DemCell cell,
                   const std::optional<FileIdentity>& read) override;
    bool take_away_water_mask(DemDataset dataset, DemCell cell,
                              const std::optional<FileIdentity>& read) override;

private:
    // A cell's heights, or its water body mask.
    struct Asked {
        DemCell cell;
        bool water = false;
    };
    using Key = std::tuple<int, int, bool>;
    void ask(DemCell cell, bool water = false);
    // Asked for and not answered, or failed within the minute; `mutex_` held.
    bool not_yet(const Key& key) const;
    bool cell_had(DemCell cell);
    bool cell_water_had(DemCell cell);
    void fetch_loop();

    const DemCoverage coverage_; // a copy: it may outlive what it was made from
    Clock now_;
    // Read on the asking thread only: cells whose heights, and whose masks,
    // are known to be had.
    std::map<std::pair<int, int>, bool> had_;
    std::map<std::pair<int, int>, bool> water_had_;
    DownloadedTiles look_;

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Asked> asked_;
    // Asked for and not yet answered, and when each failed.
    std::map<Key, bool> pending_;
    std::map<Key, std::chrono::steady_clock::time_point> failed_at_;
    int fetched_ = 0;
    int failed_ = 0;
    int water_fetched_ = 0;
    int water_failed_ = 0;
    double fetching_s_ = 0.0;
    bool stop_ = false;
    // Set as it is let go: the fetch under way is given up (FetchesGivenUp).
    std::atomic<bool> give_up_{false};
    DownloadedTiles tiles_;
    std::thread thread_;
};

// Every runway in the world: OurAirports' `runways.csv` at its pinned commit,
// from the cache or fetched into it, read (world/runways.hpp). See
// docs/ASSETS.md.
std::vector<RunwayEnd> world_runways(const std::filesystem::path& cache, const Fetch& fetch);

// **Where the runways are fetched from**: GitHub's raw host, or
// platform::runways_source() when a test names one. Throws RunwayError if it
// names one that weather_service_allowed refuses.
std::string runways_host();

// The EGM2008 5-minute geoid's zip, its pin and its sources: a copy in a
// GitHub repository at a fixed commit first, GeographicLib's own SourceForge
// distribution after. tests/data/downloads/files.txt lists the same. See
// docs/ASSETS.md.
PinnedFile egm2008_geoid_file();

// The EGM2008 5-minute geoid, from the cache or fetched into it. See
// docs/ASSETS.md.
Geoid egm2008_geoid(const std::filesystem::path& cache, const Fetch& fetch);

} // namespace glideslope::world
