#include "gfx/cesium_log.hpp"

#include "platform/credentials.hpp"

#include <spdlog/sinks/sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <spdlog/spdlog.h>

#include <string>
#include <string_view>
#include <utility>

namespace glideslope::gfx {

namespace {

// Standard error, with every credential withheld from what is written to it
// (platform/credentials.hpp). Cesium Native names the URL of what failed -
// "Received status code 429 for tileset https://tile.googleapis.com/v1/
// 3dtiles/root.json?key=..." at error level, for one - and a URL to Google
// carries the key it was asked with, the user's own on that way in.
class WithholdingSink final : public spdlog::sinks::sink {
public:
    void log(const spdlog::details::log_msg& msg) override {
        const std::string said = platform::without_credentials(
            std::string_view(msg.payload.data(), msg.payload.size()));
        spdlog::details::log_msg withheld = msg;
        withheld.payload = spdlog::string_view_t(said.data(), said.size());
        out_->log(withheld);
    }
    void flush() override {
        out_->flush();
    }
    void set_pattern(const std::string& pattern) override {
        out_->set_pattern(pattern);
    }
    void set_formatter(std::unique_ptr<spdlog::formatter> formatter) override {
        out_->set_formatter(std::move(formatter));
    }

private:
    std::shared_ptr<spdlog::sinks::sink> out_ =
        std::make_shared<spdlog::sinks::stderr_sink_mt>();
};

} // namespace

std::shared_ptr<spdlog::logger> cesium_log() {
    // Once: spdlog refuses a logger of a name it already holds.
    static const std::shared_ptr<spdlog::logger> log = [] {
        auto made = std::make_shared<spdlog::logger>(
            "glideslope", std::make_shared<WithholdingSink>());
        // Warnings and worse only. Cesium Native says at info level which
        // URLs it fetched: every tile, which is not what goes wrong. What
        // goes wrong is still said.
        made->set_level(spdlog::level::warn);
        spdlog::register_logger(made);
        return made;
    }();
    return log;
}

void log_to_standard_error() {
    static const bool done = [] {
        spdlog::set_default_logger(cesium_log());
        spdlog::set_level(spdlog::level::warn);
        return true;
    }();
    (void)done;
}

} // namespace glideslope::gfx
