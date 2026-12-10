#include "as_started.hpp"
#include "harness.hpp"

#include "copilot/copilot.hpp"
#include "copilot/planner.hpp"
#include "copilot/provider.hpp"
#include "frontend/briefs.hpp"
#include "frontend/route_file.hpp"
#include "sim/catalogue.hpp"
#include "sim/controller.hpp"
#include "sim/figures.hpp"
#include "sim/learnt.hpp"
#include "sim/runway_condition.hpp"
#include "sim/terrain.hpp"
#include "world/json.hpp"
#include "world/weather.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <thread>
#include <vector>

using glideslope::copilot::Post;
using glideslope::copilot::ProviderError;
using glideslope::test::check;
using glideslope::test::fail;
using glideslope::world::Json;

namespace {

glideslope::platform::HttpResponse answered(int status, const std::string& body) {
    glideslope::platform::HttpResponse r;
    r.status = status;
    r.body.assign(body.begin(), body.end());
    return r;
}

// What was sent through a stand-in Post, and what it answered.
struct Sent {
    glideslope::platform::HttpRequest request;
    std::string body;
};

// A Post that keeps what it is sent and answers from `answers` in turn.
Post stand_in(std::vector<Sent>& sent, std::vector<glideslope::platform::HttpResponse> answers) {
    auto next = std::make_shared<std::size_t>(0);
    auto kept = std::make_shared<std::vector<glideslope::platform::HttpResponse>>(std::move(answers));
    return [&sent, next, kept](const glideslope::platform::HttpRequest& request,
                               const std::string& body) {
        sent.push_back({request, body});
        return (*kept)[std::min((*next)++, kept->size() - 1)];
    };
}

std::string header(const glideslope::platform::HttpRequest& r, const std::string& name) {
    for (const auto& [n, v] : r.headers) {
        if (n == name) {
            return v;
        }
    }
    return {};
}

std::string openai_answer(const std::string& text) {
    return glideslope::world::write_json(Json::make_object(
        {{"choices", Json::make_array({Json::make_object(
                         {{"message", Json::make_object({{"role", Json::make_string("assistant")},
                                                         {"content", Json::make_string(text)}})}})})}}));
}

std::string anthropic_answer(const std::string& text) {
    return glideslope::world::write_json(Json::make_object(
        {{"content", Json::make_array({Json::make_object(
                         {{"type", Json::make_string("text")}, {"text", Json::make_string(text)}})})}}));
}

std::filesystem::path scratch(const std::string& name) {
    const auto dir = std::filesystem::path(GLIDESLOPE_TEST_DOWNLOADS_DIR) / "test-scratch";
    std::filesystem::create_directories(dir);
    const auto path = dir / name;
    std::filesystem::remove(path);
    return path;
}

// Sydney's runways 16R and 34L, and a request to fly from them.
glideslope::copilot::PlanRequest sydney(const std::string& command) {
    glideslope::copilot::PlanRequest r;
    r.command = command;
    r.aircraft = "c172p";
    r.aircraft_name = "Cessna 172P Skyhawk";
    r.approach_kts = 62;
    r.climb_kts = 74;
    r.cruise_kts = 105;
    r.airport = "YSSY";
    glideslope::world::RunwayEnd a;
    a.airport = "YSSY";
    a.ident = "16R";
    a.latitude_deg = -33.929401;
    a.longitude_deg = 151.171997;
    a.elevation_ft = 8;
    a.heading_deg = 168;
    a.length_m = 3962;
    glideslope::world::RunwayEnd b = a;
    b.ident = "34L";
    b.latitude_deg = -33.964298;
    b.longitude_deg = 151.181;
    b.elevation_ft = 14;
    b.heading_deg = 348;
    r.runways = {a, b};
    return r;
}

const std::string good_plan = "aircraft c172p\n"
                              "runway 34L -33.964298 151.181000 14 348 3962\n"
                              "takeoff 800\n"
                              "waypoint CLIMB -33.92 151.19 3000 80\n"
                              "orbit CBD -33.8688 151.2093 1500 3000 90 0 left\n";

// A provider that answers from a script, for the planner's tests.
class Scripted : public glideslope::copilot::Provider {
public:
    explicit Scripted(std::vector<std::string> answers) : answers_(std::move(answers)) {}
    std::string name() const override {
        return "scripted";
    }
    std::string model() const override {
        return "none";
    }
    std::string answer(const std::string&,
                       const std::vector<glideslope::copilot::Turn>& conversation) override {
        conversations.push_back(conversation);
        return answers_.at(std::min(asked_++, answers_.size() - 1));
    }
    std::vector<std::vector<glideslope::copilot::Turn>> conversations;

private:
    std::vector<std::string> answers_;
    std::size_t asked_ = 0;
};

} // namespace

GLIDESLOPE_TEST(each_provider_is_asked_as_its_api_has_it_and_its_answer_read) {
    for (const std::string name : {"openai", "anthropic"}) {
        std::vector<Sent> sent;
        const bool openai = name == "openai";
        auto provider = glideslope::copilot::make_provider(
            name, "the-key", "", stand_in(sent, {answered(200, openai ? openai_answer("a plan")
                                                                      : anthropic_answer("a plan"))}));
        const std::string said = provider->answer(
            "the instructions", {{"user", "take off"}, {"assistant", "no"}, {"user", "again"}});
        check(said == "a plan", name + "'s answer read: " + said);
        check(sent.size() == 1, name + " asked once");
        const Json body = glideslope::world::parse_json(sent[0].body);
        if (openai) {
            check(sent[0].request.url == "https://api.openai.com/v1/chat/completions" &&
                      header(sent[0].request, "Authorization") == "Bearer the-key" &&
                      header(sent[0].request, "Content-Type") == "application/json",
                  "OpenAI: its URL, and the key as a bearer token");
            check(body.at("model").string() == glideslope::copilot::default_openai_model,
                  "OpenAI: its dated default model");
            const auto& m = body.at("messages").array();
            check(m.size() == 4 && m[0].at("role").string() == "system" &&
                      m[0].at("content").string() == "the instructions" &&
                      m[1].at("role").string() == "user" && m[2].at("role").string() == "assistant" &&
                      m[3].at("content").string() == "again",
                  "OpenAI: the instructions as the system message, then every turn in order");
        } else {
            check(sent[0].request.url == "https://api.anthropic.com/v1/messages" &&
                      header(sent[0].request, "x-api-key") == "the-key" &&
                      header(sent[0].request, "anthropic-version") == "2023-06-01",
                  "Anthropic: its URL, its key header and its version");
            check(body.at("model").string() == glideslope::copilot::default_anthropic_model &&
                      body.at("system").string() == "the instructions" &&
                      body.at("max_tokens").number() > 0,
                  "Anthropic: its model, the instructions as system, and a token limit");
            const auto& m = body.at("messages").array();
            check(m.size() == 3 && m[0].at("role").string() == "user" &&
                      m[2].at("content").string() == "again",
                  "Anthropic: every turn in order");
        }

        // An error is the service's own words, and a key is never among them.
        std::vector<Sent> refused_sent;
        auto refusing = glideslope::copilot::make_provider(
            name, "the-key", "a-model",
            stand_in(refused_sent,
                     {answered(401, "{\"error\":{\"message\":\"Incorrect API key provided: "
                                    "the-key\"}}")}));
        try {
            (void)refusing->answer("i", {{"user", "u"}});
            fail(name + ": an error status was taken for an answer");
        } catch (const ProviderError& e) {
            const std::string why = e.what();
            // The service echoed the key; the error says what it said, less that.
            check(why.find("401") != std::string::npos &&
                      why.find("Incorrect API key provided: [the key]") != std::string::npos &&
                      why.find("the-key") == std::string::npos,
                  name + ": the error said as the service said it, less the key: " + why);
        }
        check(glideslope::world::parse_json(refused_sent[0].body).at("model").string() == "a-model",
              name + ": the model asked for is the one asked");
    }
}

GLIDESLOPE_TEST(a_provider_with_no_key_is_refused_and_one_played_back_needs_none) {
    std::vector<Sent> sent;
    std::size_t refused = 0;
    for (const std::string name : {"openai", "anthropic"}) {
        try {
            (void)glideslope::copilot::make_provider(name, "", "", stand_in(sent, {answered(200, "")}));
            fail(name + " was made with no key");
        } catch (const ProviderError& e) {
            check(std::string(e.what()).find(name == "openai" ? "openai-key" : "anthropic-key") !=
                      std::string::npos,
                  name + ": refused, saying where its key is read from: " + e.what());
            ++refused;
        }
        (void)glideslope::copilot::make_provider(name, "", "", stand_in(sent, {answered(200, "")}),
                                                 true);
    }
    try {
        (void)glideslope::copilot::make_provider("gemini", "k", "", stand_in(sent, {answered(200, "")}));
        fail("a provider that is not one was made");
    } catch (const ProviderError&) {
        ++refused;
    }
    check(refused == 3 && sent.empty(), "both providers without a key, and one that is not a "
                                        "provider, refused, and nothing sent");
}

GLIDESLOPE_TEST(a_recording_plays_back_only_the_requests_it_recorded_and_holds_no_key) {
    const auto file = scratch("copilot-recording.jsonl");
    std::vector<Sent> sent;
    const Post recorded = glideslope::copilot::recording(
        stand_in(sent, {answered(200, "first"), answered(429, "second")}), file);
    glideslope::platform::HttpRequest request;
    request.url = "https://api.example/v1";
    request.headers = {{"Authorization", "Bearer secret-key-123"}};
    (void)recorded(request, "one");
    (void)recorded(request, "two");

    std::ifstream in(file, std::ios::binary);
    const std::string text(std::istreambuf_iterator<char>(in), {});
    check(text.find("secret-key-123") == std::string::npos && text.find("Authorization") == std::string::npos,
          "the recording holds no header, so no key");

    const Post played = glideslope::copilot::playback(file);
    const auto first = played(request, "one");
    const auto second = played(request, "two");
    check(first.status == 200 && std::string(first.body.begin(), first.body.end()) == "first" &&
              second.status == 429 && std::string(second.body.begin(), second.body.end()) == "second",
          "each answer played back, status and body, in order");
    std::size_t refused = 0;
    try {
        (void)played(request, "three");
        fail("an exchange past the recording was answered");
    } catch (const ProviderError&) {
        ++refused;
    }
    const Post again = glideslope::copilot::playback(file);
    try {
        (void)again(request, "not one");
        fail("a request other than the one recorded was answered");
    } catch (const ProviderError& e) {
        check(std::string(e.what()).find("recorded again") != std::string::npos,
              std::string("refused, saying it must be recorded again: ") + e.what());
        ++refused;
    }
    glideslope::platform::HttpRequest elsewhere = request;
    elsewhere.url = "https://api.example/v2";
    try {
        (void)glideslope::copilot::playback(file)(elsewhere, "one");
        fail("a request to another URL was answered");
    } catch (const ProviderError&) {
        ++refused;
    }
    check(refused == 3, "one too many, another body and another URL: three refused");
}

GLIDESLOPE_TEST(a_plan_from_words_is_checked_and_refused_back_to_the_model_until_it_can_be_flown) {
    // Every way a plan is refused, each told back to the model, which then
    // answers with the plan that can be flown.
    const std::vector<std::pair<std::string, std::string>> wrong{
        {"take off and climb", "line 1: no command \"take\""},
        {"aircraft pa28\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
         "waypoint A -33.92 151.19 3000 80\n",
         "for aircraft pa28, not c172p"},
        {"aircraft c172p\nstart -33.9 151.2 3000 0 90\nwaypoint A -33.92 151.19 3000 80\n",
         "does not take off"},
        {"aircraft c172p\nrunway 34L -33.964 151.181 14 348 3962\ntakeoff 800\n"
         "waypoint A -33.92 151.19 3000 80\n",
         "not one of the runway lines given"},
        {"aircraft c172p\nrunway 07 -33.943699 151.164001 16 74 2530\ntakeoff 800\n"
         "waypoint A -33.92 151.19 3000 80\n",
         "not one of the runway lines given"},
        {"aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
         "waypoint A -33.92 151.19 400 80\n",
         "below 514 ft"},
        {"aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
         "waypoint A -33.92 151.19 3000 50\n",
         "outside 62 to 126 kt"},
        {"aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
         "orbit A -33.92 151.19 3000 3000 140 1 left\n",
         "outside 62 to 126 kt"},
        {"aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
         "waypoint MELBOURNE -37.8136 144.9631 3000 100\n",
         "more than 200"},
    };
    std::size_t covered = 0;
    for (const auto& [plan, why] : wrong) {
        Scripted model({plan, good_plan});
        const auto planned = glideslope::copilot::plan_from_words(
            model, sydney("take off, climb to 3,000 ft and orbit the CBD"));
        check(planned.attempts == 2 && planned.refused.size() == 1 &&
                  planned.refused[0].find(why) != std::string::npos,
              "refused for \"" + why + "\", not: " +
                  (planned.refused.empty() ? std::string("nothing") : planned.refused[0]));
        check(model.conversations.size() == 2 && model.conversations[1].size() == 3 &&
                  model.conversations[1][1].role == "assistant" &&
                  model.conversations[1][1].text == plan &&
                  model.conversations[1][2].text.find(why) != std::string::npos,
              "and the refusal told back to the model after its own answer: " + why);
        check(planned.plan.takeoff && planned.plan.takeoff->runway.name == "34L" &&
                  planned.plan.waypoints.size() == 2 && planned.plan.waypoints[1].orbit,
              "then the plan that can be flown is taken");
        ++covered;
    }
    check(covered == wrong.size() && covered == 9, "nine ways wrong, every one refused");

    // A fence round the plan is not the plan's; a plan that is right first
    // time is taken first time; and the request carries the command, the
    // aircraft's speeds and every runway line.
    Scripted fenced({"```\n" + good_plan + "```\n"});
    const auto first = glideslope::copilot::plan_from_words(fenced, sydney("orbit the CBD"));
    check(first.attempts == 1 && first.text == good_plan, "a fenced plan taken, less its fence");
    const std::string& asked = fenced.conversations[0][0].text;
    for (const char* part : {"The pilot says: orbit the CBD", "c172p", "62 kt on the approach",
                             "from 62 to 126 kt", "An orbit's radius must be at least",
                             "It stands at YSSY",
                             "runway 16R -33.929401 151.171997 8 168 3962",
                             "runway 34L -33.964298 151.181000 14 348 3962"}) {
        check(asked.find(part) != std::string::npos,
              std::string("the request says \"") + part + "\":\n" + asked);
    }

    // **A runway end with no elevation** is not offered, and a plan taking off
    // from it is refused: its heights could not be checked against it.
    glideslope::copilot::PlanRequest with_unknown = sydney("take off");
    glideslope::world::RunwayEnd unknown = with_unknown.runways[0];
    unknown.ident = "07";
    unknown.latitude_deg = -33.943699;
    unknown.longitude_deg = 151.164001;
    unknown.heading_deg = 74;
    unknown.elevation_ft = std::numeric_limits<double>::quiet_NaN();
    with_unknown.runways.push_back(unknown);
    check(glideslope::copilot::planning_request(with_unknown).find("runway 07") == std::string::npos,
          "an end with no elevation is not offered");
    Scripted from_unknown({"aircraft c172p\nrunway 07 -33.943699 151.164001 0 74 3962\n"
                           "takeoff 800\nwaypoint A -33.92 151.19 3000 80\n",
                           good_plan});
    const auto planned_unknown = glideslope::copilot::plan_from_words(from_unknown, with_unknown);
    check(planned_unknown.refused.size() == 1 &&
              planned_unknown.refused[0].find("not one of the runway lines given") != std::string::npos,
          "a plan taking off from it is refused");
    glideslope::copilot::PlanRequest none_known = with_unknown;
    none_known.runways = {unknown};
    Scripted never_asked({good_plan});
    try {
        (void)glideslope::copilot::plan_from_words(never_asked, none_known);
        fail("a plan was asked for where no runway says its elevation");
    } catch (const ProviderError& e) {
        check(std::string(e.what()).find("says its elevation") != std::string::npos &&
                  never_asked.conversations.empty(),
              std::string("refused before the model is asked: ") + e.what());
    }

    // Refused every time, it is an error saying why each was.
    Scripted stubborn({"take off"});
    try {
        (void)glideslope::copilot::plan_from_words(stubborn, sydney("take off"));
        fail("a plan refused three times was taken");
    } catch (const ProviderError& e) {
        check(std::string(e.what()).find("3 plans were each refused") != std::string::npos &&
                  stubborn.conversations.size() == 3,
              std::string("three answers, each refused, and said so: ") + e.what());
    }
}

GLIDESLOPE_TEST(a_plan_from_the_ground_may_end_in_a_landing_on_a_runway_it_was_told_of_and_on_no_other) {
    // **Offered as the copilot is**: the command, and where it may land.
    auto request = sydney("take off, fly to Bankstown and land there");
    glideslope::world::RunwayEnd ysbk;
    ysbk.airport = "YSBK";
    ysbk.ident = "29C";
    ysbk.latitude_deg = -33.9268;
    ysbk.longitude_deg = 150.996002;
    ysbk.elevation_ft = 26;
    ysbk.heading_deg = 285;
    ysbk.length_m = 1100;
    request.fields = {request.runways[0], request.runways[1], ysbk};
    const std::string instructions = glideslope::copilot::planning_instructions();
    check(instructions.find("land NAME LATITUDE LONGITUDE ELEVATION_FT HEADING_DEG LENGTH_M") !=
                  std::string::npos &&
              instructions.find("`land`, last") != std::string::npos,
          "the planner is told how to land:\n" + instructions);
    const std::string asked = glideslope::copilot::planning_request(request);
    check(asked.find("Runways it may land on") != std::string::npos &&
              asked.find("YSBK runway 29C -33.926800 150.996002 26 285 1100") != std::string::npos &&
              asked.find("YSSY runway 16R -33.929401 151.171997 8 168 3962") != std::string::npos,
          "and the runways it may land on, as the copilot is:\n" + asked);

    const std::string from_34l = "aircraft c172p\n"
                                 "runway 34L -33.964298 151.181000 14 348 3962\n"
                                 "takeoff 800\n";
    const std::string to_bankstown = "waypoint EAST_OF_YSBK -33.93 151.05 1500 90\n";
    const std::string land_29c = "land YSBK_29C -33.926800 150.996002 26 285 1100\n";
    const std::string lands = from_34l + to_bankstown + land_29c;
    Scripted first_time({lands});
    const auto planned = glideslope::copilot::plan_from_words(first_time, request);
    check(planned.attempts == 1 && planned.plan.landing &&
              planned.plan.landing->name == "YSBK_29C" &&
              planned.plan.landing->heading_deg == 285.0 && planned.plan.waypoints.size() == 1,
          "a plan ending in a landing on a runway it was told of is taken, first time");

    // **Every way a landing is refused**, each told back and then the plan
    // that lands taken: the copilot's checks (copilot::landing_refusal), and
    // `land` last.
    auto no_approach = request;
    no_approach.approach_kts = 0;
    no_approach.slowest_kts = 62;
    auto told_none = request;
    told_none.fields.clear();
    auto unknown_height = request;
    unknown_height.fields.back().elevation_ft = std::numeric_limits<double>::quiet_NaN();
    // An aircraft needing more than 29C's 1100 m less a 60 m displaced
    // threshold: refused for its length, as the runway data has it.
    auto too_short = request;
    too_short.landing_need_m = 1100.0 - 60.0 + 1.0;
    too_short.fields.back().displaced_m = 60.0;
    struct Refusal {
        const glideslope::copilot::PlanRequest* request;
        std::string plan;
        std::string says;
    };
    const std::vector<Refusal> refusals{
        {&request, from_34l + land_29c + to_bankstown, "`land` is the last line"},
        {&request, from_34l + to_bankstown + "land YSBK_29C -33.9 151.0 26 285 1100\n",
         "none of the runways"},
        {&request, from_34l + to_bankstown + "land YSBK_11C -33.926800 150.996002 26 105 1100\n",
         "none of the runways"},
        {&request, from_34l + "orbit ROUND -33.93 151.05 1500 1500 90 0 left\n" + land_29c,
         "goes round for ever"},
        {&no_approach, lands, "no approach speed"},
        {&told_none, lands, "none of the runways"},
        {&unknown_height, lands, "none of the runways"},
        {&too_short, lands, "has 1040 m to land on, and the aircraft needs 1041 m"},
    };
    std::size_t covered = 0;
    for (const Refusal& r : refusals) {
        Scripted model({r.plan, from_34l + to_bankstown});
        const auto then = glideslope::copilot::plan_from_words(model, *r.request);
        check(then.attempts == 2 && then.refused.size() == 1 &&
                  then.refused[0].find(r.says) != std::string::npos,
              "\"" + r.plan + "\" is refused, saying \"" + r.says + "\": " +
                  (then.refused.empty() ? std::string("it was taken") : then.refused[0]));
        check(model.conversations.size() == 2 &&
                  model.conversations[1][2].text.find(r.says) != std::string::npos,
              "and the refusal is told back to the model: " + r.says);
        ++covered;
    }
    check(covered == 8 && refusals.size() == 8, "all 8 ways a plan's landing is refused were tried");
    check(glideslope::copilot::planning_request(no_approach).find(
              "It has no approach speed, so a plan for it does not land") != std::string::npos &&
              glideslope::copilot::planning_request(no_approach).find("Runways it may land on") ==
                  std::string::npos,
          "an aircraft with no approach speed is told it does not land, and offered no runway");
    check(glideslope::copilot::planning_request(unknown_height).find("YSBK runway") ==
              std::string::npos,
          "a runway with no elevation is not offered to land on");
}

// **The brief tells the approach speed the AI will fly**, at the loading
// she will have - her model's own, which a server flies - not her figures'
// speed for theirs. Every aircraft: each one with an approach speed (16) is
// put on final at her model's weight and handed to the AI as a server hands
// her (with her learnt landing, where she has one); her brief's approach
// speed must be what her approach autopilot is given, to the knot it is
// told in. Every aircraft has one since the F-22A's stall was measured from
// her model (2026-11-02); one with none would be briefed none.
GLIDESLOPE_TEST(every_aircrafts_brief_tells_the_approach_speed_the_ai_flies_her_at_for_her_models_weight) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const auto catalogue = glideslope::sim::read_catalogue(data);
    std::size_t told = 0;
    std::size_t none = 0;
    for (const auto& entry : catalogue) {
        const glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, entry.id);
        const auto speeds = glideslope::sim::landing_speeds(data, entry.model);
        if (!speeds) {
            check(brief.approach_kts == 0.0,
                  entry.id + " publishes no approach speed and is briefed none");
            ++none;
            continue;
        }
        glideslope::sim::Aircraft aircraft(data / "jsbsim", entry.model);
        aircraft.set_terrain(std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; },
            [water = entry.seaplane](double, double) { return water; }));
        glideslope::sim::Runway runway;
        runway.name = "SYNTH_09";
        runway.threshold_lat_deg = 0.0;
        runway.threshold_lon_deg = 0.0;
        runway.heading_deg = 90.0;
        runway.length_m = 3000.0;
        glideslope::sim::InitialConditions ic;
        ic.latitude_deg = 0.0;
        ic.longitude_deg = -0.03;
        ic.altitude_ft = 1000.0;
        ic.heading_deg = 90.0;
        ic.airspeed_kts = speeds->vref_kts;
        ic.engine_running = true;
        ic.flaps = speeds->flap;
        aircraft.initialize(ic);
        glideslope::sim::Controller controller(aircraft, glideslope::test::controls_as_started(aircraft));
        if (const auto policy = glideslope::sim::learnt_landing(data, entry.model)) {
            controller.to_ai_approach(runway, *speeds, policy);
        } else {
            controller.to_ai_approach(runway, *speeds);
        }
        const double flown = controller.lander()->speeds().vref_kts;
        std::printf("  %-13s %8.0f lb: figures %5.1f kt, flown %5.1f, briefed %3.0f\n",
                    entry.id.c_str(), aircraft.property("inertia/weight-lbs"), speeds->vref_kts,
                    flown, brief.approach_kts);
        check(brief.approach_kts == std::round(flown),
              entry.id + " is briefed " + std::to_string(brief.approach_kts) +
                  " kt and flown at " + std::to_string(flown));
        ++told;
    }
    check(told == 16 && none == 0 && told + none == catalogue.size(),
          "every aircraft: " + std::to_string(told) + " briefed a speed and " +
              std::to_string(none) + " none, of " + std::to_string(catalogue.size()));
}

// **Every aircraft is refused a runway just too short for it, and given one
// just long enough**, by the one landing check both the copilot and the
// planner ask (copilot::landing_refusal), its need from its figures file:
// synthetic runways a metre either side of it, one with a displaced
// threshold, so the length that counts is the one landed on. An aircraft
// whose file publishes no landing distance is named, and refused nothing for
// length - even a 10 m runway. **And wet, it needs 1.15 times as much** (14
// CFR 121.195(d)), or her manual's own wet distance where her figures give
// one (the F-15C, sim::wet_landing_need_m): the runway a metre long dry is
// refused it wet, saying so, and one a metre over its wet need is given it.
GLIDESLOPE_TEST(every_aircraft_is_refused_a_runway_shorter_than_it_needs_to_land_on_and_given_a_longer_one) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const auto catalogue = glideslope::sim::read_catalogue(data);
    // The aircraft whose files give no landing distance at all
    // (`<no_landing_distance>`), saying why: the flying boat. (The F-22A
    // was too, until her landing was measured, 2026-11-02.)
    const std::vector<std::string> unpublished{"short_s23"};
    constexpr std::size_t aircraft = 16;
    check(catalogue.size() == aircraft,
          "the catalogue holds " + std::to_string(catalogue.size()) + " aircraft, not " +
              std::to_string(aircraft));
    std::size_t refused_and_taken = 0;
    std::vector<std::string> without;
    for (const auto& entry : catalogue) {
        const glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, entry.id);
        const glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(data, entry.id, std::nullopt);
        check(request.landing_need_m == brief.landing_need_m,
              entry.id + ": the planner and the copilot are held to the same need");
        // An approach speed to land at, whatever it is: what is asked here is
        // the length.
        const double approach_kts = 100.0;
        const double need_m = brief.landing_need_m;
        const auto runway = [](double length_m, double displaced_m) {
            glideslope::world::RunwayEnd end;
            end.airport = "SYNTH";
            end.ident = "09";
            end.latitude_deg = 0.0;
            end.longitude_deg = 0.0;
            end.elevation_ft = 0.0;
            end.heading_deg = 90.0;
            end.length_m = length_m;
            end.displaced_m = displaced_m;
            return end;
        };
        const auto landing_on = [](const glideslope::world::RunwayEnd& end) {
            glideslope::sim::FlightPlan plan;
            glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
            r.name = "SYNTH_09";
            plan.landing = r;
            return plan;
        };
        // Wet, as the frontends brief it.
        // Wet within a kilometre of the synthetic runway, at 0, 0.
        const glideslope::world::WetRunways wet_here{0.0, 0.0, 1000.0, {}};
        const glideslope::copilot::PlanRequest wet_request =
            glideslope::frontend::plan_request_for(data, entry.id, wet_here);
        check(wet_request.wet_runways && !request.wet_runways &&
                  wet_request.wet_landing_need_m == brief.wet_landing_need_m &&
                  brief.wet_landing_need_m ==
                      glideslope::sim::wet_landing_need_m(data, entry.model) &&
                  (entry.model == "f15c" ||
                   std::abs(brief.wet_landing_need_m -
                            need_m * glideslope::sim::wet_landing_factor) < 1e-9),
              entry.id + ": briefed wet, it needs her own wet figure (the F-15C) or 1.15 "
                         "times as much, for the planner too");
        const auto why_when = [&](const glideslope::world::RunwayEnd& end, bool wet) {
            return glideslope::copilot::landing_refusal(
                approach_kts, need_m, brief.wet_landing_need_m,
                brief.landing_distance_m, brief.reverse_thrust,
                wet ? std::optional<glideslope::world::WetRunways>(wet_here)
                    : std::nullopt,
                landing_on(end), {end});
        };
        const auto why = [&](const glideslope::world::RunwayEnd& end) {
            return why_when(end, false);
        };
        if (need_m <= 0.0) {
            without.push_back(entry.id);
            check(why(runway(10.0, 0.0)).empty() && why_when(runway(10.0, 0.0), true).empty(),
                  entry.id + " publishes no landing distance, and is refused nothing for length");
            continue;
        }
        const auto short_of = runway(need_m - 1.0, 0.0);
        const auto long_enough = runway(need_m + 1.0, 0.0);
        // As long, less a displaced threshold that takes it under.
        const auto displaced = runway(need_m + 1.0, 2.0);
        const std::string short_why = why(short_of);
        const std::string displaced_why = why(displaced);
        const double wet_need_m = brief.wet_landing_need_m;
        const std::string wet_why = why_when(long_enough, true);
        const std::string wet_long_why = why_when(runway(wet_need_m + 1.0, 0.0), true);
        const bool ok = short_why.find("to land on, and the aircraft needs") != std::string::npos &&
                        displaced_why.find("to land on") != std::string::npos &&
                        why(long_enough).empty() &&
                        wet_why.find("on a wet runway") != std::string::npos &&
                        why_when(runway(wet_need_m - 1.0, 0.0), true).find("on a wet runway") !=
                            std::string::npos &&
                        wet_long_why.empty();
        check(ok, entry.id + " needs " + std::to_string(need_m) + " m: just short \"" +
                      short_why + "\", displaced \"" + displaced_why + "\", just long \"" +
                      why(long_enough) + "\", wet \"" + wet_why + "\", wet and long \"" +
                      wet_long_why + "\"");
        refused_and_taken += ok ? 1U : 0U;
    }
    check(without == unpublished, "the aircraft with no landing distance is the one named, "
                                  "and no other");
    check(refused_and_taken + without.size() == aircraft &&
              refused_and_taken == aircraft - unpublished.size(),
          std::to_string(refused_and_taken) + " of " +
              std::to_string(aircraft - unpublished.size()) +
              " aircraft with a landing distance refused short and given long");
}

// **The five that publish no landing distance are refused a runway shorter
// than their measured one**: the J-3 Cub, Mosquito, F-35B, B-2A and F-22A
// each carry the runway her model used, threshold to stop, landed by the
// approach autopilot (`glideslope_cli land`; 2026-10-13, and the F-22A's
// 2026-11-02, at 1.3 times her measured slowest steady flight), as a
// `measured` landing distance - the figure pinned here, so a change to a
// file is seen - and both the copilot and the planner refuse a runway a
// metre shorter, from the brief and the plan request the frontends make, and
// take one a metre longer. One with no approach speed is refused a landing
// on any runway, even 10 km of one. The flying boat is the one aircraft the
// check does not apply to.
GLIDESLOPE_TEST(the_five_with_no_published_landing_distance_are_refused_a_runway_shorter_than_a_measured_one) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    struct Measured {
        const char* id;
        double ft;
    };
    const std::vector<Measured> measured{
        {"j3cub", 1500.0}, {"mosquito-fb6", 5700.0}, {"f35b", 8500.0}, {"b2", 9100.0},
        {"f22", 8400.0}};
    // **The same set the re-fly tests find**: tests/CMakeLists.txt makes a
    // `the_<aircraft>_lands_within_her_measured_landing_distance` for each
    // figures file whose landing distance is measured, read from the files,
    // and fails to configure unless there are five. Here every aircraft in
    // the catalogue is read, and those measured must be the five pinned.
    {
        std::vector<std::string> found;
        for (const auto& entry : glideslope::sim::read_catalogue(data)) {
            if (glideslope::sim::read_published_figures(data / "figures" / (entry.model + ".xml"))
                    .landing_basis == "measured") {
                found.push_back(entry.id);
            }
        }
        std::vector<std::string> pinned;
        for (const Measured& m : measured) {
            pinned.emplace_back(m.id);
        }
        std::sort(found.begin(), found.end());
        std::sort(pinned.begin(), pinned.end());
        check(found == pinned, "the aircraft whose landing distance is measured are the " +
                                   std::to_string(pinned.size()) + " pinned here, " +
                                   std::to_string(found.size()) + " found");
    }
    const auto runway = [](double length_m) {
        glideslope::world::RunwayEnd end;
        end.airport = "SYNTH";
        end.ident = "09";
        end.heading_deg = 90.0;
        end.length_m = length_m;
        return end;
    };
    const auto landing_on = [](const glideslope::world::RunwayEnd& end) {
        glideslope::sim::FlightPlan plan;
        glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
        r.name = "SYNTH_09";
        plan.landing = r;
        return plan;
    };
    std::size_t refused = 0;
    for (const Measured& m : measured) {
        const auto entry = glideslope::sim::find_aircraft(data, m.id);
        const glideslope::sim::PublishedFigures f = glideslope::sim::read_published_figures(
            data / "figures" / (entry.model + ".xml"));
        const glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, m.id);
        const glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(data, m.id, std::nullopt);
        const double need_m = m.ft * 0.3048;
        check(f.landing_basis == "measured" && std::abs(brief.landing_need_m - need_m) < 1e-6 &&
                  request.landing_need_m == brief.landing_need_m && brief.approach_kts > 0.0,
              std::string(m.id) + " is briefed her measured " + std::to_string(m.ft) +
                  " ft, with an approach speed to land at: " + f.landing_basis + ", " +
                  std::to_string(brief.landing_need_m) + " m");
        const auto short_of = runway(need_m - 1.0);
        const auto long_enough = runway(need_m + 1.0);
        const std::string copilot_why = glideslope::copilot::landing_refusal(
            brief.approach_kts, brief.landing_need_m, brief.wet_landing_need_m,
            brief.landing_distance_m, brief.reverse_thrust, std::nullopt,
            landing_on(short_of), {short_of});
        const std::string planner_why = glideslope::copilot::landing_refusal(
            request.approach_kts, request.landing_need_m, request.wet_landing_need_m,
            request.landing_distance_m, request.reverse_thrust, request.wet_runways,
            landing_on(short_of), {short_of});
        const std::string long_why = glideslope::copilot::landing_refusal(
            brief.approach_kts, brief.landing_need_m, brief.wet_landing_need_m,
            brief.landing_distance_m, brief.reverse_thrust, std::nullopt,
            landing_on(long_enough), {long_enough});
        const bool ok = copilot_why.find("to land on, and the aircraft needs") != std::string::npos &&
                        planner_why == copilot_why && long_why.empty();
        check(ok, std::string(m.id) + ": a metre short \"" + copilot_why + "\", planned \"" +
                      planner_why + "\", a metre over \"" + long_why + "\"");
        refused += ok ? 1U : 0U;
    }
    check(refused == 5 && measured.size() == 5,
          std::to_string(refused) + " of the five refused a short runway");
    // **And one with no approach speed is refused every landing**, saying so:
    // none in the catalogue since the F-22A's stall was measured from her
    // model (2026-11-02), so her brief with its approach speed taken out.
    glideslope::copilot::Brief f22 = glideslope::frontend::brief_for(data, "f22");
    f22.approach_kts = 0.0;
    const auto ten_km = runway(10000.0);
    const std::string f22_why = glideslope::copilot::landing_refusal(
        f22.approach_kts, f22.landing_need_m, f22.wet_landing_need_m,
        f22.landing_distance_m, f22.reverse_thrust, std::nullopt, landing_on(ten_km),
        {ten_km});
    check(f22_why == "the aircraft has no approach speed to land at",
          "with no approach speed, a landing on 10 km of runway is refused for it: \"" +
              f22_why + "\"");
}

// **The F-35B's two landings, each judged as it is flown**: a plan's `land`
// on a runway is flown by the approach autopilot as a rolling landing, so it
// is held to her measured rolling figure (8,500 ft) - refused a runway a
// metre short of it by the copilot's check and the planner's alike, given
// one a metre over; and a plan's `land_vertically` needs no runway - it is
// flown to a hover over its point and let down (sim::Controller) - so no
// runway length refuses it: with no runway told, and with only a runway a
// metre short told, neither check refuses it. Four judgements, counted.
GLIDESLOPE_TEST(the_f35b_is_held_to_her_rolling_figure_on_a_runway_and_refused_no_vertical_landing_for_length) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, "f35b");
    const glideslope::copilot::PlanRequest request =
        glideslope::frontend::plan_request_for(data, "f35b", std::nullopt);
    check(std::abs(brief.landing_need_m - 8500.0 * 0.3048) < 1e-6,
          "her need is her rolling 8,500 ft: " + std::to_string(brief.landing_need_m) + " m");
    const auto runway = [](double length_m) {
        glideslope::world::RunwayEnd end;
        end.airport = "SYNTH";
        end.ident = "09";
        end.heading_deg = 90.0;
        end.length_m = length_m;
        return end;
    };
    const auto short_of = runway(brief.landing_need_m - 1.0);
    const auto long_enough = runway(brief.landing_need_m + 1.0);
    glideslope::sim::FlightPlan rolling;
    {
        glideslope::sim::Runway r = glideslope::world::as_runway(short_of, short_of.elevation_ft);
        r.name = "SYNTH_09";
        rolling.landing = r;
    }
    glideslope::sim::FlightPlan rolling_long;
    {
        glideslope::sim::Runway r =
            glideslope::world::as_runway(long_enough, long_enough.elevation_ft);
        r.name = "SYNTH_09";
        rolling_long.landing = r;
    }
    glideslope::sim::FlightPlan vertical;
    glideslope::sim::FlightPlan::VerticalLanding pad;
    pad.name = "PAD";
    pad.latitude_deg = 0.01;
    pad.longitude_deg = 0.01;
    pad.hover_s = 30.0;
    vertical.vertical_landing = pad;
    std::size_t judged = 0;
    const auto both = [&](const glideslope::sim::FlightPlan& plan,
                          const std::vector<glideslope::world::RunwayEnd>& fields) {
        const std::string copilot_why = glideslope::copilot::landing_refusal(
            brief.approach_kts, brief.landing_need_m, brief.wet_landing_need_m,
            brief.landing_distance_m, brief.reverse_thrust, std::nullopt, plan, fields);
        const std::string planner_why = glideslope::copilot::landing_refusal(
            request.approach_kts, request.landing_need_m, request.wet_landing_need_m,
            request.landing_distance_m, request.reverse_thrust, request.wet_runways,
            plan, fields);
        check(copilot_why == planner_why,
              "the copilot's \"" + copilot_why + "\" and the planner's \"" + planner_why + "\"");
        ++judged;
        return copilot_why;
    };
    const std::string short_why = both(rolling, {short_of});
    check(short_why.find("to land on, and the aircraft needs") != std::string::npos,
          "a rolling landing a metre short: \"" + short_why + "\"");
    check(both(rolling_long, {long_enough}).empty(), "a rolling landing a metre over refused");
    check(both(vertical, {}).empty(), "a vertical landing with no runway told refused");
    check(both(vertical, {short_of}).empty(),
          "a vertical landing with only a short runway told refused");
    check(judged == 4, std::to_string(judged) + " judgements, not 4");
}

GLIDESLOPE_TEST(the_runways_a_plan_may_land_on_are_the_nearest_airports_whole_and_no_more_than_the_caps) {
    // **Synthetic airports** on the meridian, `km` north of the origin, each
    // with `ends` runway ends there: no downloaded data.
    using glideslope::world::RunwayEnd;
    const auto airport = [](const std::string& name, double km, int ends, bool elevation = true) {
        std::vector<RunwayEnd> out;
        for (int i = 0; i < ends; ++i) {
            RunwayEnd e;
            e.airport = name;
            e.ident = std::to_string(i + 1);
            e.latitude_deg = km / 111.2 + 0.0001 * i;
            e.longitude_deg = 0.0;
            e.elevation_ft = elevation ? 10.0 : std::numeric_limits<double>::quiet_NaN();
            e.heading_deg = 10.0 * i;
            e.length_m = 1000;
            out.push_back(e);
        }
        return out;
    };
    const auto joined = [](std::initializer_list<std::vector<RunwayEnd>> parts) {
        std::vector<RunwayEnd> out;
        for (const auto& p : parts) {
            out.insert(out.end(), p.begin(), p.end());
        }
        return out;
    };
    const auto offered = [](const std::vector<RunwayEnd>& fields) {
        std::vector<std::pair<std::string, int>> out;
        for (const RunwayEnd& e : fields) {
            if (out.empty() || out.back().first != e.airport) {
                out.emplace_back(e.airport, 0);
            }
            ++out.back().second;
        }
        return out;
    };
    const auto said = [](const std::vector<std::pair<std::string, int>>& airports) {
        std::string out;
        for (const auto& [name, n] : airports) {
            out += name + " (" + std::to_string(n) + ") ";
        }
        return out;
    };
    using glideslope::frontend::landing_fields;
    using glideslope::frontend::most_landing_airports;
    using glideslope::frontend::most_landing_fields;
    check(most_landing_airports == 4 && most_landing_fields == 24,
          "the caps are four airports and 24 runway ends");

    // Two big airports near - six ends each, as Sydney's and Bankstown's -
    // and a third, smaller one further: the third is offered. So is a
    // fourth; a fifth is past the airports' cap, one 60 km off past the
    // radius, and one whose only end has no elevation is not an airport to
    // land at.
    const auto home = airport("HOME", 0, 6);
    const auto all = joined({home, airport("BIG", 5, 6), airport("UNKNOWN", 10, 1, false),
                             airport("THIRD", 20, 2), airport("FOURTH", 25, 2),
                             airport("FIFTH", 30, 2), airport("FAR", 60, 2)});
    const auto near = offered(landing_fields(all, home));
    const std::vector<std::pair<std::string, int>> expected{
        {"HOME", 6}, {"BIG", 6}, {"THIRD", 2}, {"FOURTH", 2}};
    check(near == expected,
          "the nearest four airports, each whole: " + said(expected) + "- not " + said(near));

    // An airport with more ends than are left under the cap is passed over
    // whole, not cut short, and the next nearest offered.
    const auto crowded = offered(landing_fields(
        joined({home, airport("GIANT", 3, 20), airport("BIG", 5, 6), airport("THIRD", 20, 2)}),
        home));
    const std::vector<std::pair<std::string, int>> without_giant{
        {"HOME", 6}, {"BIG", 6}, {"THIRD", 2}};
    check(crowded == without_giant,
          "26 ends would pass the cap of 24, so GIANT is passed over: " + said(without_giant) +
              "- not " + said(crowded));

    // None where the airport says no elevation.
    check(landing_fields(all, airport("HOME", 0, 2, false)).empty(),
          "nothing offered from an airport with no elevation");
}

GLIDESLOPE_TEST(a_task_file_names_its_aircraft_airport_and_words_and_anything_else_is_refused) {
    // The server's own, as committed.
    std::ifstream in(std::filesystem::path(GLIDESLOPE_TEST_PROJECT_DIR) / "assets" / "tasks" /
                         "sydney-cbd-orbit.task",
                     std::ios::binary);
    check(static_cast<bool>(in), "the committed task is there to read");
    const glideslope::copilot::Task task =
        glideslope::copilot::parse_task(std::string(std::istreambuf_iterator<char>(in), {}));
    check(task.aircraft == "c172p" && task.airport == "YSSY" &&
              task.command == "take off, climb to 3,000 ft and orbit the CBD",
          "the committed task reads as the words the recordings were asked: " + task.command);
    // Each way of being wrong, each refused, saying what is wrong with it: an
    // unknown line, a key with no value, each of the three missing, each of
    // the three given twice, and a tab after a key.
    const std::vector<std::pair<std::string, std::string>> wrong{
        {"aircraft c172p\nairport YSSY\ntask go\nfly left\n", "is not aircraft, airport or task"},
        {"aircraft c172p\nairport\ntask go\n", "is not aircraft, airport or task"},
        {"airport YSSY\ntask go\n", "names its aircraft, its airport and its task"},
        {"aircraft c172p\ntask go\n", "names its aircraft, its airport and its task"},
        {"aircraft c172p\nairport YSSY\n", "names its aircraft, its airport and its task"},
        {"aircraft c172p\naircraft pa28\nairport YSSY\ntask go\n", "gives aircraft a second time"},
        {"aircraft c172p\nairport YSSY\nairport YSBK\ntask go\n", "gives airport a second time"},
        {"aircraft c172p\nairport YSSY\ntask go\ntask stay\n", "gives task a second time"},
        {"aircraft c172p\nairport\tYSSY\ntask go\n", "has a tab after its key"},
    };
    std::size_t refused = 0;
    for (const auto& [text, why] : wrong) {
        try {
            (void)glideslope::copilot::parse_task(text);
            fail("a task was read from: " + text);
        } catch (const ProviderError& e) {
            check(std::string(e.what()).find(why) != std::string::npos,
                  "the task \"" + text + "\" is refused saying \"" + why + "\", not: " + e.what());
            ++refused;
        }
    }
    check(refused == wrong.size(), "every wrong task refused: " + std::to_string(refused) +
                                       " of " + std::to_string(wrong.size()));
}

namespace {

// The Cessna the copilot is told of, and the pilot's task.
glideslope::copilot::Brief cessna_brief() {
    glideslope::copilot::Brief b;
    b.aircraft = "c172p";
    b.aircraft_name = "Cessna 172P Skyhawk";
    b.approach_kts = 62;
    b.climb_kts = 74;
    b.cruise_kts = 105;
    b.task = "follow the coast north to Palm Beach";
    return b;
}

// Off Bondi at 2,000 ft, heading north at 100 kt, over the sea.
glideslope::copilot::Situation off_bondi(bool engine_running) {
    glideslope::copilot::Situation now;
    now.seconds = 60;
    now.latitude_deg = -33.89;
    now.longitude_deg = 151.28;
    now.altitude_ft = 2000;
    now.ground_ft = 0;
    now.heading_deg = 0;
    now.airspeed_kts = 100;
    now.vertical_speed_fpm = 0;
    now.engine_running = engine_running;
    now.event = engine_running ? "a routine look" : "the engine has stopped";
    return now;
}

} // namespace

// **A waypoint the copilot marks `flyover` is flown over**: both models are
// told the word and what it does; an answer with it is read with that
// waypoint flown over and the others flown by; it is sent so (the one way a
// plan becomes a `COPILOT_ROUTE`, frontend::route_of) and read back so; and
// the route being flown, told back to the copilot, says it. A route with no
// waypoint flown over is told back as before. Each of the 3 waypoints'
// kinds is checked, counted.
GLIDESLOPE_TEST(a_waypoint_the_copilot_marks_flyover_is_flown_over_and_sent_and_shown_back_so) {
    check(glideslope::copilot::copilot_instructions().find(
              "waypoint NAME LATITUDE LONGITUDE ALTITUDE_FT AIRSPEED_KT [flyover]") !=
                  std::string::npos &&
              glideslope::copilot::copilot_instructions().find("Marked `flyover`, it is flown over") !=
                  std::string::npos,
          "the copilot is told of `flyover` and what it does");
    check(glideslope::copilot::planning_instructions().find(
              "waypoint NAME LATITUDE LONGITUDE ALTITUDE_FT AIRSPEED_KT [flyover]") !=
                  std::string::npos &&
              glideslope::copilot::planning_instructions().find(
                  "Marked `flyover`, it is flown over") != std::string::npos,
          "and so is the planner");

    const auto brief = cessna_brief();
    const auto running = off_bondi(true);
    const auto change = glideslope::copilot::read_change(
        brief, running,
        "waypoint BONDI -33.8910 151.2770 1500 100\n"
        "waypoint OPERA_HOUSE -33.8568 151.2153 1500 100 flyover\n"
        "orbit MANLY -33.7970 151.2880 1500 1500 100 0 right\n");
    check(glideslope::copilot::change_refusal(brief, running, change).empty(),
          "a route with a waypoint flown over may be flown");
    const std::vector<bool> over{false, true, false};
    const glideslope::net::CopilotRoute sent = glideslope::frontend::route_of(change.plan);
    const std::vector<std::uint8_t> body = glideslope::net::write(sent);
    glideslope::net::CopilotRoute got;
    check(glideslope::net::read(std::span<const std::uint8_t>(body.data(), body.size()), got) &&
              got.waypoints.size() == 3,
          "the route is sent and read back");
    std::size_t kinds = 0;
    for (std::size_t i = 0; i < over.size() && i < change.plan.waypoints.size() &&
                            i < got.waypoints.size();
         ++i) {
        check(change.plan.waypoints[i].fly_over == over[i] && got.waypoints[i].fly_over == over[i],
              change.plan.waypoints[i].name + (over[i] ? " is" : " is not") + " flown over, read "
                  "and sent");
        ++kinds;
    }
    check(kinds == 3, "all 3 waypoints' kinds were checked, not " + std::to_string(kinds));

    auto flying = running;
    flying.route = change.plan.waypoints;
    const std::string told = glideslope::copilot::situation_text(brief, flying);
    check(told.find("waypoint OPERA_HOUSE -33.8568 151.2153 1500 100 flyover\n") !=
                  std::string::npos &&
              told.find("waypoint BONDI -33.8910 151.2770 1500 100\n") != std::string::npos,
          "the route being flown is told back with the waypoint flown over marked:\n" + told);
    flying.route[1].fly_over = false;
    check(glideslope::copilot::situation_text(brief, flying).find("flyover") == std::string::npos,
          "and a route with none flown over says nothing of it");
}

GLIDESLOPE_TEST(a_copilots_answer_is_read_as_keep_or_a_route_and_refused_wherever_it_cannot_be_flown) {
    const auto brief = cessna_brief();
    const auto running = off_bondi(true);
    const auto stopped = off_bondi(false);
    auto gliding = stopped;
    gliding.gliding_kts = 68;
    // Why an answer is refused, or empty when it is flown.
    const auto verdict = [&](const glideslope::copilot::Situation& now, const std::string& answer) {
        try {
            const auto change = glideslope::copilot::read_change(brief, now, answer);
            return glideslope::copilot::change_refusal(brief, now, change);
        } catch (const glideslope::sim::FlightPlanError& e) {
            return std::string(e.what());
        }
    };

    // Taken: keep, a route, a route in a fence, and with the engine stopped
    // a glide - or keep while one is flown.
    const auto kept = glideslope::copilot::read_change(brief, running, "keep\n");
    check(kept.keep && !kept.glide_kts, "`keep` alone keeps what is flown");
    const auto route = glideslope::copilot::read_change(
        brief, running,
        "```\nwaypoint MANLY -33.80 151.30 2000 100\n"
        "orbit BARRENJOEY -33.58 151.33 1500 2000 90 2 right\n```\n");
    check(!route.keep && !route.glide_kts && route.plan.waypoints.size() == 2 &&
              route.plan.start && route.plan.start->latitude_deg == -33.89 &&
              route.plan.waypoints[1].orbit && route.plan.waypoints[1].orbit->turns == 2 &&
              route.plan.waypoints[1].orbit->right,
          "a route, less its fence, is a plan flown from where the aircraft is");
    check(glideslope::copilot::change_refusal(brief, running, route).empty(),
          "and it may be flown");
    const auto glide = glideslope::copilot::read_change(
        brief, stopped, "glide 68\norbit YSSY -33.95 151.18 1500 1000 68 0 left\n");
    check(!glide.keep && glide.glide_kts == 68.0 &&
              glideslope::copilot::change_refusal(brief, stopped, glide).empty(),
          "with the engine stopped, a glide to a field is flown");
    check(verdict(gliding, "keep").empty(), "and kept while it is flown");
    check(verdict(stopped, "glide 68\nwaypoint YSSY_34L -33.96 151.18 14 60\n"
                           "orbit YSSY -33.95 151.18 800 14 60 0 left\n")
              .empty(),
          "a glide's heights and airspeeds are not flown, so neither is held to anything");

    // Refused: every way, each saying why. The space is these seventeen.
    std::string thirteen;
    for (int i = 0; i < 13; ++i) {
        thirteen += "waypoint W" + std::to_string(i) + " -33.80 151.30 2000 100\n";
    }
    struct Refusal {
        const glideslope::copilot::Situation* now;
        std::string answer;
        std::string says;
    };
    const std::vector<Refusal> refusals{
        {&running, "", "empty"},
        {&running, "turn left now", "none of keep, glide, waypoint, orbit or land"},
        {&running, "keep\nwaypoint A -33.80 151.30 2000 100", "an answer alone"},
        {&stopped, "waypoint A -33.80 151.30 2000 68\nglide 68", "the first line"},
        {&stopped, "glide sixty\nwaypoint A -33.80 151.30 2000 68", "the first line"},
        {&running, "glide 68\nwaypoint A -33.80 151.30 2000 68", "the engine is running"},
        {&stopped, "glide 90\nwaypoint A -33.80 151.30 2000 90", "a glide at 90 kt, outside 62 to 74"},
        {&stopped, "waypoint A -33.80 151.30 2000 68", "must begin with `glide"},
        {&stopped, "keep", "nothing glides"},
        {&running, "waypoint A -33.80 151.30 400 100", "below 500 ft"},
        {&running, "waypoint A -33.80 151.30 2000 140", "outside 62 to 126"},
        {&running, "waypoint A -35.80 151.30 2000 100", "more than 200"},
        {&running, "orbit A -33.80 151.30 500 2000 100 1 left", "radius"},
        {&stopped, "glide 68\norbit A -33.80 151.30 550 14 60 1 left", "too tight to glide round at 68"},
        // What could not be sent to a server (`COPILOT_ROUTE`): a name of
        // 33 letters, 13 waypoints, and round an orbit 256 times.
        {&running, "waypoint " + std::string(33, 'N') + " -33.80 151.30 2000 100",
         "letters, digits and underscores or fewer"},
        {&running, thirteen, "at most 12"},
        {&running, "orbit A -33.80 151.30 2000 2000 100 256 left", "at most 255"},
    };
    std::size_t covered = 0;
    for (const Refusal& r : refusals) {
        const std::string why = verdict(*r.now, r.answer);
        check(why.find(r.says) != std::string::npos,
              "\"" + r.answer + "\" is refused, saying \"" + r.says + "\": " +
                  (why.empty() ? "it was taken" : why));
        ++covered;
    }
    check(covered == 17 && refusals.size() == 17, "all 17 ways an answer is refused were tried");
}

// **A copilot's route may end in a landing** (`land`, last), on a runway it
// was told of - within 100 m of its threshold and 5 degrees of its heading -
// under power, by an aircraft with an approach speed, after no orbit flown
// for ever; and on nothing else. The space is the one taken and these eight.
GLIDESLOPE_TEST(a_copilots_route_may_end_in_a_landing_on_a_runway_it_was_told_of_and_on_no_other) {
    const auto brief = cessna_brief();
    auto no_approach = brief;
    no_approach.approach_kts = 0;
    auto running = off_bondi(true);
    glideslope::world::RunwayEnd yssy;
    yssy.airport = "YSSY";
    yssy.ident = "16R";
    yssy.latitude_deg = -33.929401;
    yssy.longitude_deg = 151.171997;
    yssy.elevation_ft = 8;
    yssy.heading_deg = 168;
    yssy.length_m = 3962;
    running.fields = {yssy};
    auto stopped = off_bondi(false);
    stopped.fields = running.fields;
    const auto told = glideslope::copilot::situation_text(brief, running);
    check(told.find("YSSY runway 16R") != std::string::npos,
          "the copilot is told the runway it may land on");
    check(glideslope::copilot::copilot_instructions().find(
              "land NAME LATITUDE LONGITUDE ELEVATION_FT HEADING_DEG LENGTH_M") !=
              std::string::npos,
          "and how to land on it");

    const std::string to_16r = "land YSSY_16R -33.929401 151.171997 8 168 3962\n";
    const auto landing = glideslope::copilot::read_change(
        brief, running, "waypoint NORTH_HEAD -33.82 151.29 2000 90\n" + to_16r);
    check(landing.plan.landing && landing.plan.landing->name == "YSSY_16R" &&
              landing.plan.landing->heading_deg == 168.0 &&
              glideslope::copilot::change_refusal(brief, running, landing).empty(),
          "a route ending in a landing on a runway it was told of is flown");
    check(glideslope::copilot::landing_field(running, *landing.plan.landing) ==
              &running.fields.front(),
          "and the runway it lands on is that one");

    const auto verdict = [&](const glideslope::copilot::Brief& b,
                             const glideslope::copilot::Situation& now, const std::string& answer) {
        try {
            const auto change = glideslope::copilot::read_change(b, now, answer);
            return glideslope::copilot::change_refusal(b, now, change);
        } catch (const glideslope::sim::FlightPlanError& e) {
            return std::string(e.what());
        }
    };
    struct Refusal {
        const glideslope::copilot::Brief* brief;
        const glideslope::copilot::Situation* now;
        std::string answer;
        std::string says;
    };
    const std::string north = "waypoint NORTH_HEAD -33.82 151.29 2000 90\n";
    const std::vector<Refusal> refusals{
        {&brief, &running, to_16r + north, "the last line"},
        {&brief, &running, north + "land YSSY_16R -33.939 151.172 8 168 3962", "none of the runways"},
        {&brief, &running, north + "land YSSY_34L -33.929401 151.171997 8 348 3962",
         "none of the runways"},
        {&brief, &stopped, "glide 68\n" + north + to_16r, "a glide does not land"},
        {&brief, &running, "orbit ROUND -33.82 151.29 2000 2000 90 0 left\n" + to_16r,
         "goes round for ever"},
        {&no_approach, &running, north + to_16r, "no approach speed"},
        {&brief, &running, north + "land YSSY-16R -33.929401 151.171997 8 168 3962",
         "letters, digits and underscores"},
        {&brief, &running, north + "land YSSY_16R -33.929401 151.171997 8 168", "land NAME"},
    };
    std::size_t covered = 0;
    for (const Refusal& r : refusals) {
        const std::string why = verdict(*r.brief, *r.now, r.answer);
        check(why.find(r.says) != std::string::npos,
              "\"" + r.answer + "\" is refused, saying \"" + r.says + "\": " +
                  (why.empty() ? "it was taken" : why));
        ++covered;
    }
    check(covered == 8 && refusals.size() == 8, "all 8 ways a landing is refused were tried");
}

GLIDESLOPE_TEST(a_copilots_answer_refused_is_told_back_to_the_model_until_one_can_be_flown) {
    const auto brief = cessna_brief();
    Scripted second_time({"waypoint A -33.80 151.30 400 100",
                          "waypoint A -33.80 151.30 2000 100"});
    const auto change = glideslope::copilot::decide(second_time, brief, off_bondi(true));
    check(change.attempts == 2 && change.refused.size() == 1 &&
              change.refused[0].find("below 500 ft") != std::string::npos,
          "the first answer refused, the second flown");
    check(second_time.conversations.size() == 2 &&
              second_time.conversations[1].size() == 3 &&
              second_time.conversations[1][2].text.find("below 500 ft") != std::string::npos,
          "the model is told why, and asked again");
    check(second_time.conversations[0][0].text.find("follow the coast north to Palm Beach") !=
                  std::string::npos &&
              second_time.conversations[0][0].text.find("a routine look") != std::string::npos,
          "it is told the pilot's task and why it is asked");

    Scripted stubborn({"turn left"});
    try {
        (void)glideslope::copilot::decide(stubborn, brief, off_bondi(true));
        fail("an answer refused three times was taken");
    } catch (const ProviderError& e) {
        check(stubborn.conversations.size() == 3 &&
                  std::string(e.what()).find("answers were each refused") != std::string::npos,
              std::string("three answers, each refused, and said so: ") + e.what());
    }
}

namespace {

// A provider that answers `keep` only once let go, and says whether it was
// let go or gave up waiting - a minute, far longer than the steps it waits
// for take on the slowest machine - after which it answers at once.
class Held : public glideslope::copilot::Provider {
public:
    std::string name() const override {
        return "held";
    }
    std::string model() const override {
        return "none";
    }
    std::string answer(const std::string&, const std::vector<glideslope::copilot::Turn>&) override {
        std::unique_lock lock(m_);
        if (!let_go_cv_.wait_for(lock, std::chrono::minutes(1), [this] { return let_go_; })) {
            // Given up on, it answers at once from then on: a copilot that
            // waited for it is seen to have been answered too soon, not hung.
            gave_up_ = true;
            let_go_ = true;
        }
        return "keep";
    }
    void let_go() {
        {
            std::lock_guard lock(m_);
            let_go_ = true;
        }
        let_go_cv_.notify_all();
    }
    bool gave_up() {
        std::lock_guard lock(m_);
        return gave_up_;
    }

private:
    std::mutex m_;
    std::condition_variable let_go_cv_;
    bool let_go_ = false;
    bool gave_up_ = false;
};

} // namespace

GLIDESLOPE_TEST(the_copilot_asks_on_a_thread_of_its_own_and_the_step_never_waits_for_the_model) {
    auto held = std::make_unique<Held>();
    Held& model = *held;
    glideslope::copilot::Copilot copilot(std::move(held), cessna_brief());
    check(copilot.ask(off_bondi(true)), "asked");
    check(copilot.asking(), "and a question is outstanding");
    // Ten simulated seconds of steps, each asking for the answer and asking
    // again, while the model has not answered: none waits, or the model is
    // never let go and gives up a minute later.
    constexpr int steps = 10 * 120;
    int stepped = 0;
    int asked_again = 0;
    int answered = 0;
    for (; stepped < steps; ++stepped) {
        answered += copilot.answered() ? 1 : 0;
        asked_again += copilot.ask(off_bondi(true)) ? 1 : 0;
    }
    model.let_go();
    check(stepped == steps && answered == 0 && asked_again == 0,
          "1200 steps with the model thinking: nothing answered, nothing asked again (" +
              std::to_string(answered) + " answered, " + std::to_string(asked_again) +
              " asked again)");
    // Picked up between steps once it has come.
    std::optional<glideslope::copilot::Change> change;
    while (!change) {
        change = copilot.answered();
        std::this_thread::yield();
    }
    check(change->keep && !copilot.asking(), "the answer is taken once, and nothing is outstanding");
    check(!model.gave_up(), "the model was let go by the steps, not given up on");
    check(!copilot.answered(), "and taken only once");
}

GLIDESLOPE_TEST(a_recording_played_back_but_its_numbers_answers_a_request_whose_figures_moved_and_no_other) {
    const auto file = scratch("copilot-numbers.jsonl");
    std::vector<Sent> sent;
    const Post recorded = glideslope::copilot::recording(stand_in(sent, {answered(200, "keep")}), file);
    glideslope::platform::HttpRequest request;
    request.url = "https://api.example/v1";
    (void)recorded(request, "at -33.8900 151.2800, 2000 ft, vertical speed -3 ft a minute");

    const auto body = [](const glideslope::platform::HttpResponse& r) {
        return std::string(r.body.begin(), r.body.end());
    };
    const auto moved = "at -33.8911 151.2799, 2004 ft, vertical speed 12.5 ft a minute";
    check(body(glideslope::copilot::playback(file, glideslope::copilot::Match::but_numbers)(
              request, moved)) == "keep",
          "its figures moved, its words the same: answered");
    std::size_t refused = 0;
    try {
        (void)glideslope::copilot::playback(file)(request, moved);
        fail("played back exactly, a request whose figures moved was answered");
    } catch (const ProviderError&) {
        ++refused;
    }
    try {
        (void)glideslope::copilot::playback(file, glideslope::copilot::Match::but_numbers)(
            request, "at -33.8900 151.2800, 2000 ft, the engine stopped");
        fail("a request in other words was answered");
    } catch (const ProviderError& e) {
        check(std::string(e.what()).find("recorded again") != std::string::npos, e.what());
        ++refused;
    }
    check(refused == 2, "moved figures played back exactly, and other words: both refused");
}

// **Runways nearby come nearest first**, and two at nearly the same distance
// swap places in a flight flown a little differently: the coast recording
// broke so (PROJECT_STATUS, 2026-10-02). Played back but its numbers, the
// same runways in the other order are the same question; another runway,
// or the route's waypoints in another order, are not.
GLIDESLOPE_TEST(a_recording_played_back_but_its_numbers_answers_the_same_runways_listed_in_another_order) {
    const auto brief = cessna_brief();
    const auto end = [](const std::string& airport, const std::string& ident, double lat,
                        double lon) {
        glideslope::world::RunwayEnd e;
        e.airport = airport;
        e.ident = ident;
        e.latitude_deg = lat;
        e.longitude_deg = lon;
        e.elevation_ft = 21;
        e.heading_deg = 154;
        e.length_m = 3962;
        return e;
    };
    const auto runway_34l = end("YSSY", "34L", -33.9615, 151.1797);
    const auto runway_16r = end("YSSY", "16R", -33.9310, 151.1690);
    const auto runway_29 = end("YSBK", "29", -33.9200, 150.9970);
    const auto waypoint = [](const std::string& name, double lat) {
        glideslope::sim::Waypoint w;
        w.name = name;
        w.latitude_deg = lat;
        w.longitude_deg = 151.28;
        w.altitude_ft = 2000;
        w.airspeed_kts = 100;
        return w;
    };
    const auto told = [&](std::vector<glideslope::world::RunwayEnd> fields,
                          std::vector<glideslope::sim::Waypoint> route) {
        auto now = off_bondi(true);
        now.fields = std::move(fields);
        now.route = std::move(route);
        // As a provider sends it: the situation, a string in a JSON body.
        return glideslope::world::write_json(Json::make_object(
            {{"input", Json::make_string(glideslope::copilot::situation_text(brief, now))}}));
    };
    const auto route = std::vector{waypoint("BONDI", -33.89), waypoint("MANLY", -33.80)};
    const auto file = scratch("copilot-runway-order.jsonl");
    std::vector<Sent> sent;
    glideslope::platform::HttpRequest request;
    request.url = "https://api.example/v1";
    (void)glideslope::copilot::recording(stand_in(sent, {answered(200, "keep")}), file)(
        request, told({runway_34l, runway_16r, runway_29}, route));
    const auto played = [&] {
        return glideslope::copilot::playback(file, glideslope::copilot::Match::but_numbers);
    };

    const auto swapped = told({runway_16r, runway_34l, runway_29}, route);
    const auto reply = played()(request, swapped);
    check(std::string(reply.body.begin(), reply.body.end()) == "keep",
          "the same runways in another order: answered");
    std::size_t refused = 0;
    const std::vector<std::pair<std::string, std::string>> others = {
        {"played back exactly", swapped},
        {"another runway in one's place", told({runway_16r, runway_29, runway_29}, route)},
        {"the route's waypoints in another order",
         told({runway_34l, runway_16r, runway_29}, {route[1], route[0]})}};
    for (const auto& [what, body] : others) {
        try {
            (void)(what == "played back exactly" ? glideslope::copilot::playback(file)
                                                 : played())(request, body);
            fail(what + ": answered");
        } catch (const ProviderError&) {
            ++refused;
        }
    }
    check(refused == others.size(), "each other question refused: " + std::to_string(refused) +
                                        " of " + std::to_string(others.size()));
}

// **A copilot going away gives up its question at once**: the model's
// request is abandoned (platform::HttpRequest::abandon) rather than waited
// out, so quitting is not held up by a model thinking. The stand-in service
// answers only when its request is abandoned, or after a minute, which is
// far longer than any machine takes to get there, and says which.
GLIDESLOPE_TEST(a_copilot_going_away_gives_up_its_question_at_once) {
    auto seen = std::make_shared<std::atomic<int>>(0); // 1 abandoned, 2 waited out
    auto asked = std::make_shared<std::atomic<bool>>(false);
    const Post never_answers = [seen, asked](const glideslope::platform::HttpRequest& request,
                                             const std::string&) {
        *asked = true;
        const auto until = std::chrono::steady_clock::now() + std::chrono::minutes(1);
        while (std::chrono::steady_clock::now() < until) {
            if (request.abandon != nullptr && request.abandon->load()) {
                *seen = 1;
                throw glideslope::platform::HttpError("abandoned");
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        *seen = 2;
        return answered(200, openai_answer("keep"));
    };
    {
        glideslope::copilot::Copilot copilot(
            glideslope::copilot::make_provider("openai", "the-key", "", never_answers),
            cessna_brief());
        check(copilot.ask(off_bondi(true)), "asked");
        while (!*asked) {
            std::this_thread::yield();
        }
    }
    check(*seen == 1, "the request was abandoned as the copilot went, not waited out (" +
                          std::string(*seen == 2 ? "waited out" : "neither") + ")");
}

// **A plan or a route outside the speeds its aircraft holds clean is
// refused, and the model is told them**: an aircraft whose slowest is above
// its approach speed - a jet's approach speed is a flaps-down figure, and a
// plan is flown clean - and whose fastest is not a fifth over its cruise
// (sim::plan_speeds). Told to the planner and to the copilot, each saying
// why the slowest is not the approach speed; refused below the slowest and
// above the fastest by both, and taken at each. Where neither is given, the
// approach speed and a fifth over the cruise, as before.
GLIDESLOPE_TEST(a_plan_or_route_outside_the_speeds_its_aircraft_holds_clean_is_refused_and_the_model_told_them) {
    // The Cessna made a jet: 62 kt on the approach, but 80 the slowest and
    // 120, not 126, the fastest.
    glideslope::copilot::PlanRequest request = sydney("take off and orbit the CBD");
    request.slowest_kts = 80;
    request.fastest_kts = 120;
    const std::string asked = glideslope::copilot::planning_request(request);
    const std::string radius_at_80 =
        std::to_string(static_cast<int>(std::ceil(glideslope::sim::least_orbit_radius_m(80.0)))) +
        " m at 80 kt";
    for (const std::string& part : {std::string("62 kt on the approach"),
                                    std::string("every airspeed from 80 to 120 kt"),
                                    std::string("never slower than 80: a plan is flown clean, "
                                                "and the approach speed is for flaps down"),
                                    radius_at_80}) {
        check(asked.find(part) != std::string::npos,
              "the request says \"" + part + "\":\n" + asked);
    }
    const auto plan_at = [](int kts) {
        return "aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
               "waypoint CLIMB -33.92 151.19 3000 " + std::to_string(kts) + "\n";
    };
    for (const int kts : {70, 79, 121, 126}) {
        Scripted model({plan_at(kts), plan_at(100)});
        const auto planned = glideslope::copilot::plan_from_words(model, request);
        check(planned.refused.size() == 1 &&
                  planned.refused[0].find("outside 80 to 120 kt") != std::string::npos &&
                  model.conversations.size() == 2 &&
                  model.conversations[1][2].text.find("outside 80 to 120 kt") != std::string::npos,
              "a plan at " + std::to_string(kts) + " kt is refused and told back: " +
                  (planned.refused.empty() ? std::string("taken") : planned.refused[0]));
    }
    for (const int kts : {80, 120}) {
        Scripted model({plan_at(kts)});
        check(glideslope::copilot::plan_from_words(model, request).refused.empty(),
              "a plan at " + std::to_string(kts) + " kt is taken");
    }
    // Neither given: the approach speed and a fifth over the cruise.
    glideslope::copilot::PlanRequest unsaid = sydney("take off");
    Scripted at_approach({plan_at(62)});
    check(glideslope::copilot::plan_from_words(at_approach, unsaid).refused.empty() &&
              glideslope::copilot::planning_request(unsaid).find("never slower") ==
                  std::string::npos,
          "with none given, the approach speed is taken, and nothing said of a slowest");
    // **The radius the model is told is the one its plan is held to**: the
    // approach speed is rounded to whole knots where a request is filled
    // (frontend), so the least radius said at the slowest is the least the
    // plan reader allows at that speed - an orbit at exactly it is taken,
    // a metre tighter refused.
    {
        const double least = std::ceil(glideslope::sim::least_orbit_radius_m(80.0));
        const auto orbit_at = [&](double radius_m) {
            return "aircraft c172p\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
                   "orbit CBD -33.8688 151.2093 " +
                   std::to_string(static_cast<int>(radius_m)) + " 3000 80 1 left\n";
        };
        Scripted told({orbit_at(least - 1), orbit_at(least)});
        const auto planned = glideslope::copilot::plan_from_words(told, request);
        check(planned.refused.size() == 1 &&
                  planned.refused[0].find("too tight") != std::string::npos,
              "an orbit a metre tighter than the radius told is refused, and one at it taken: " +
                  (planned.refused.empty() ? std::string("none refused") : planned.refused[0]));
    }
    // A slowest below the approach speed is the approach speed.
    unsaid.slowest_kts = 50;
    Scripted below({plan_at(55), plan_at(62)});
    check(glideslope::copilot::plan_from_words(below, unsaid).refused.size() == 1,
          "a slowest below the approach speed lets nothing below the approach through");

    // The copilot's routes, the same way: the server checks them with the
    // same function (frontend/server/main.cpp).
    glideslope::copilot::Brief brief = cessna_brief();
    brief.slowest_kts = 80;
    brief.fastest_kts = 120;
    const auto running = off_bondi(true);
    const std::string told = glideslope::copilot::situation_text(brief, running);
    check(told.find("Every airspeed from 80 to 120 kt, never slower than 80: a route is flown "
                    "clean, and the approach speed is for flaps down") != std::string::npos &&
              told.find(radius_at_80) != std::string::npos,
          "the copilot is told the slowest and fastest, and why:\n" + told);
    const auto route_at = [&](int kts) {
        const auto change = glideslope::copilot::read_change(
            brief, running, "waypoint MANLY -33.80 151.30 2000 " + std::to_string(kts) + "\n");
        return glideslope::copilot::change_refusal(brief, running, change);
    };
    for (const int kts : {70, 79, 121, 126}) {
        check(route_at(kts).find("outside 80 to 120 kt") != std::string::npos,
              "a route at " + std::to_string(kts) + " kt is refused: " + route_at(kts));
    }
    check(route_at(80).empty() && route_at(120).empty(), "at 80 and 120 kt it is flown");
}

// **Every aircraft can be planned by a model and routed by a copilot**: each
// the catalogue holds is briefed from the data as the client, the server and
// glideslope_cli brief it (frontend::brief_for, plan_request_for) - the
// F-22A and the 747-400 with their climb-away speeds measured from their
// models (2026-10-06), and one without an approach speed built from the
// F-22A's, none in the catalogue having none since 2026-11-02 - and
// for each a plan taking off from Sydney's 34L at its slowest planned speed,
// to a waypoint and round its tightest orbit, is taken first time; a route at
// that speed is taken by its copilot; and with the engine stopped, a glide
// at the middle of the speeds it may glide at. Nothing is told "0 kt".
GLIDESLOPE_TEST(every_aircraft_is_planned_and_routed_from_its_own_speeds_with_or_without_an_approach_speed) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const auto catalogue = glideslope::sim::read_catalogue(data);
    std::size_t planned = 0;
    std::size_t routed = 0;
    std::size_t glided = 0;
    std::vector<std::string> without_approach;
    for (const auto& entry : catalogue) {
        glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(data, entry.id, std::nullopt);
        const glideslope::copilot::PlanRequest at_sydney = sydney("orbit the CBD");
        request.command = at_sydney.command;
        request.airport = at_sydney.airport;
        request.runways = at_sydney.runways;
        if (request.approach_kts <= 0.0) {
            without_approach.push_back(entry.id);
        }
        const double kts = glideslope::copilot::slowest_planned_kts(request);
        const double radius_m = std::ceil(glideslope::sim::least_orbit_radius_m(kts)) + 10.0;
        char plan[400];
        std::snprintf(plan, sizeof plan,
                      "aircraft %s\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
                      "waypoint A -33.92 151.19 3000 %.0f\n"
                      "orbit B -33.8688 151.2093 %.0f 3000 %.0f 1 left\n",
                      entry.id.c_str(), kts, radius_m, kts);
        Scripted model({plan});
        const auto taken = glideslope::copilot::plan_from_words(model, request);
        const std::string& asked = model.conversations.at(0).at(0).text;
        const bool told_right =
            asked.find(" 0 kt") == std::string::npos &&
            asked.find(request.approach_kts > 0.0 ? "kt on the approach" : "kt climbing away") !=
                std::string::npos;
        check(told_right, entry.id + "'s request:\n" + asked);
        if (taken.attempts == 1 && taken.refused.empty() && told_right) {
            ++planned;
        } else {
            fail(entry.id + "'s plan was refused: " +
                 (taken.refused.empty() ? std::string("?") : taken.refused[0]));
        }

        glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, entry.id);
        brief.task = "orbit the CBD";
        const auto running = off_bondi(true);
        const std::string told = glideslope::copilot::situation_text(brief, running);
        check(told.find(" 0 kt") == std::string::npos, entry.id + " is told 0 kt:\n" + told);
        char route[200];
        std::snprintf(route, sizeof route, "orbit B -33.8688 151.2093 %.0f 3000 %.0f 1 left\n",
                      radius_m, kts);
        const auto change = glideslope::copilot::read_change(brief, running, route);
        const std::string why = glideslope::copilot::change_refusal(brief, running, change);
        check(why.empty(), entry.id + "'s route refused: " + why);
        routed += why.empty() ? 1U : 0U;

        const auto stopped = off_bondi(false);
        const auto glide = glideslope::copilot::glide_speeds(brief);
        const double glide_kts = std::round((glide.slowest_kts + glide.fastest_kts) / 2.0);
        char glide_route[200];
        std::snprintf(glide_route, sizeof glide_route,
                      "glide %.0f\norbit B -33.8688 151.2093 %.0f 21 %.0f 0 left\n", glide_kts,
                      std::ceil(glideslope::sim::least_orbit_radius_m(glide_kts)) + 10.0,
                      glide_kts);
        const auto gliding = glideslope::copilot::read_change(brief, stopped, glide_route);
        const std::string glide_why = glideslope::copilot::change_refusal(brief, stopped, gliding);
        check(glide_why.empty() && glide.slowest_kts > 0.0,
              entry.id + "'s glide at " + std::to_string(glide_kts) + " kt refused: " + glide_why);
        glided += glide_why.empty() ? 1U : 0U;
    }
    check(without_approach.empty(), "every aircraft has an approach speed");
    // **And one without**: none in the catalogue since the F-22A's stall was
    // measured from her model (2026-11-02), so her own request with its
    // approach speed taken out is planned, told her climb-away speed.
    {
        glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(data, "f22", std::nullopt);
        request.approach_kts = 0.0;
        const glideslope::copilot::PlanRequest at_sydney = sydney("orbit the CBD");
        request.command = at_sydney.command;
        request.airport = at_sydney.airport;
        request.runways = at_sydney.runways;
        const double kts = glideslope::copilot::slowest_planned_kts(request);
        const double radius_m = std::ceil(glideslope::sim::least_orbit_radius_m(kts)) + 10.0;
        char plan[400];
        std::snprintf(plan, sizeof plan,
                      "aircraft f22\nrunway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n"
                      "waypoint A -33.92 151.19 3000 %.0f\n"
                      "orbit B -33.8688 151.2093 %.0f 3000 %.0f 1 left\n",
                      kts, radius_m, kts);
        Scripted model({plan});
        const auto taken = glideslope::copilot::plan_from_words(model, request);
        const std::string& asked = model.conversations.at(0).at(0).text;
        check(asked.find(" 0 kt") == std::string::npos &&
                  asked.find("kt climbing away") != std::string::npos &&
                  asked.find("does not land") != std::string::npos &&
                  taken.attempts == 1 && taken.refused.empty(),
              "the F-22A with no approach speed is told she does not land, and planned:\n" +
                  asked);
    }
    check(planned == catalogue.size() && routed == catalogue.size() &&
              glided == catalogue.size() && catalogue.size() == 16,
          "every aircraft of the 16 planned, routed and glided: " + std::to_string(planned) +
              ", " + std::to_string(routed) + ", " + std::to_string(glided) + " of " +
              std::to_string(catalogue.size()));
}

// **A session whose METAR reports rain at the station refuses a landing on a
// runway long enough dry but short wet**, through what the server and the
// clients tell their copilots and planners: the session's weather report, as
// the server flies it, read by `frontend::wet_runways` into the copilot's
// Situation and the planner's request, held against the brief the server
// keeps for the aircraft (`frontend::brief_for`). A C172P needs 558 m dry and
// 642 m wet (1,280 ft over 50 ft, times 1.43, times 1.15); the runway has
// 600. In the same session with no rain it is taken; **and with the rain's
// station 8.1 km from the runway**, past what a METAR's present weather
// reaches (world::metar_radius_m, 8 km), it is taken too, where at 7.9 km it
// is refused.
GLIDESLOPE_TEST(a_session_whose_metar_reports_rain_refuses_a_runway_long_enough_dry_but_short_wet) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const glideslope::copilot::Brief brief = glideslope::frontend::brief_for(data, "c172p");
    glideslope::world::RunwayEnd end;
    end.airport = "YSBK";
    end.ident = "29C";
    end.latitude_deg = -33.9268;
    end.longitude_deg = 150.996002;
    end.elevation_ft = 26;
    end.heading_deg = 285;
    end.length_m = 600;
    // The station `away_m` north of the runway's threshold.
    const auto session = [&](const std::string& metar, double away_m) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = end.latitude_deg + away_m / 111195.0;
        r.surface.longitude_deg = end.longitude_deg;
        r.surface.elevation_m = 8.0;
        const double d = glideslope::sim::distance_m(end.latitude_deg, end.longitude_deg,
                                                     r.surface.latitude_deg,
                                                     r.surface.longitude_deg);
        check(std::abs(d - away_m) < 20.0,
              "the station is " + std::to_string(d) + " m away, not " + std::to_string(away_m));
        return r;
    };
    const std::string rain = "METAR YSBK 100600Z 29012KT 6000 -RA BKN015 14/12 Q1012";
    const glideslope::world::WeatherReport raining = session(rain, 0.0);
    const glideslope::world::WeatherReport raining_near = session(rain, 7900.0);
    const glideslope::world::WeatherReport raining_far = session(rain, 8100.0);
    const glideslope::world::WeatherReport dry =
        session("METAR YSBK 100600Z 29012KT 9999 FEW030 14/08 Q1012", 0.0);
    check(end.length_m > brief.landing_need_m && end.length_m < brief.wet_landing_need_m,
          "the runway is long enough dry and short wet: " + std::to_string(brief.landing_need_m) +
              " and " + std::to_string(brief.wet_landing_need_m) + " m needed");

    glideslope::copilot::Change land;
    land.keep = false;
    land.plan.aircraft = "c172p";
    glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
    r.name = "YSBK_29C";
    land.plan.landing = r;
    const auto copilot_says = [&](const glideslope::world::WeatherReport& weather) {
        glideslope::copilot::Situation now;
        now.latitude_deg = -33.92;
        now.longitude_deg = 151.02;
        now.altitude_ft = 1500;
        now.ground_ft = 20;
        now.heading_deg = 285;
        now.airspeed_kts = 90;
        now.fields = {end};
        now.wet_runways = glideslope::frontend::wet_runways(&weather);
        return glideslope::copilot::change_refusal(brief, now, land);
    };
    const auto planner_says = [&](const glideslope::world::WeatherReport& weather) {
        const glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(
                data, "c172p", glideslope::frontend::wet_runways(&weather));
        return glideslope::copilot::landing_refusal(
            request.approach_kts, request.landing_need_m, request.wet_landing_need_m,
            request.landing_distance_m, request.reverse_thrust, request.wet_runways,
            land.plan, {end});
    };
    const std::string meant =
        "the runway YSBK 29C has 600 m to land on, and the aircraft needs 642 m on a wet runway: "
        "choose a longer one";
    std::size_t refused = 0;
    for (const auto* weather : {&raining, &raining_near}) {
        const std::string wet_copilot = copilot_says(*weather);
        const std::string wet_planner = planner_says(*weather);
        check(wet_copilot == meant && wet_planner == meant,
              "in the rain the copilot and the planner refuse it as '" + meant + "': '" +
                  wet_copilot + "' and '" + wet_planner + "'");
        ++refused;
    }
    std::size_t taken = 0;
    for (const auto* weather : {&dry, &raining_far}) {
        check(copilot_says(*weather).empty() && planner_says(*weather).empty(),
              "with no rain, or rain 8.1 km off, it is taken: '" + copilot_says(*weather) +
                  "' and '" + planner_says(*weather) + "'");
        ++taken;
    }
    check(!glideslope::frontend::wet_runways(nullptr), "still air, no weather, wets nothing");
    check(refused == 2 && taken == 2,
          "refused at the station and 7.9 km off, taken dry and 8.1 km off");
}

// **A planner under the stations around it (`--weather around`) is told the
// runway its nearest station reports wet** - as one under a single station
// is told its station's - and nothing that station does not report. The
// planner's airport is YSBK, its runway 29C 600 m long: a C172P's 558 m dry
// and 642 m wet (the test above). aviationweather.gov's answer around it is
// built here, two stations each time: one 1 km north of the runway and one 5
// km south, both well inside the 8 km a METAR's weather reaches
// (world::metar_radius_m), so that only which station is nearest decides
// what the planner is told. Every case of the two walked:
// - the near raining, the far dry: told wet at the near station, refused;
// - the near dry, the far raining: told nothing wet, taken;
// - both raining: told wet at the near, refused;
// - both dry: told nothing, taken;
// - the near reporting ice on 29C in a runway-state group: told the runway
//   laid contaminated, both its ends at code 1, and the far's rain not told;
// - no station reported around it: told of no station, and nothing wet;
// - and the service not answering: thrown, as world::fetch_metars_around
//   throws - the server says so and tells that planner nothing wet.
// **Its METARs alone are asked for**, once each time: a planner is told no
// winds aloft, so none are fetched.
GLIDESLOPE_TEST(a_planner_under_the_stations_around_it_is_told_the_runway_its_nearest_station_reports_wet) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    glideslope::world::RunwayEnd end;
    end.airport = "YSBK";
    end.ident = "29C";
    end.latitude_deg = -33.9268;
    end.longitude_deg = 150.996002;
    end.elevation_ft = 26;
    end.heading_deg = 285;
    end.length_m = 600;
    glideslope::world::RunwayEnd other = end;
    other.ident = "11C";
    other.heading_deg = 105;
    // Its other end, 600 m along 285 true from 29C's.
    other.latitude_deg = end.latitude_deg + 0.0013966;
    other.longitude_deg = end.longitude_deg - 0.006284;
    const std::vector<glideslope::world::RunwayEnd> all{end, other};
    const double near_lat = end.latitude_deg + 1000.0 / 111195.0;
    const double far_lat = end.latitude_deg - 5000.0 / 111195.0;
    const auto station = [](const std::string& id, const std::string& metar, double lat,
                            double lon) {
        return "{\"icaoId\":\"" + id + "\",\"rawOb\":\"" + metar +
               "\",\"lat\":" + std::to_string(lat) + ",\"lon\":" + std::to_string(lon) +
               ",\"elev\":8}";
    };
    const std::string rain = " 100600Z 29012KT 6000 -RA BKN015 14/12 Q1012";
    const std::string dry = " 100600Z 29012KT 9999 FEW030 14/08 Q1012";
    const std::string ice = " 100600Z 29012KT 9999 FEW030 01/M02 Q1012 R29C/7900//";
    std::vector<std::string> asked;
    const auto told = [&](const std::string& near_metar, const std::string& far_metar,
                          bool reported, int status = 200) {
        const std::string body =
            reported ? "[" + station("YSBK", "METAR YSBK" + near_metar, near_lat,
                                     end.longitude_deg) +
                           "," +
                           station("YSCN", "METAR YSCN" + far_metar, far_lat,
                                   end.longitude_deg) +
                           "]"
                     : "[]";
        asked.clear();
        const glideslope::world::Fetch fetch = [&, status](const std::string& url) {
            asked.push_back(url);
            glideslope::platform::HttpResponse r;
            r.status = status;
            if (status == 200 && url.find("/api/data/metar?bbox=") != std::string::npos) {
                r.body.assign(body.begin(), body.end());
            }
            return r;
        };
        const glideslope::frontend::StationWet found = glideslope::frontend::wet_runways_around(
            end.latitude_deg, end.longitude_deg, fetch, all, std::chrono::milliseconds(1));
        check(asked.size() == 1 && asked.front().find("/api/data/metar?bbox=") != std::string::npos,
              "the METARs around it alone asked for, once: " + std::to_string(asked.size()) +
                  " requests");
        check(found.station == (reported ? "YSBK" : ""),
              "told of the nearest station, YSBK, where any is reported: '" + found.station +
                  "'");
        return found.wet;
    };
    glideslope::sim::FlightPlan land;
    land.aircraft = "c172p";
    glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
    r.name = "YSBK_29C";
    land.landing = r;
    const auto planner_says = [&](const std::optional<glideslope::world::WetRunways>& wet) {
        const glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(data, "c172p", wet);
        return glideslope::copilot::landing_refusal(
            request.approach_kts, request.landing_need_m, request.wet_landing_need_m,
            request.landing_distance_m, request.reverse_thrust, request.wet_runways, land,
            {end});
    };
    const auto at_near = [&](const std::optional<glideslope::world::WetRunways>& wet) {
        return wet && std::abs(wet->latitude_deg - near_lat) < 1e-4 &&
               std::abs(wet->longitude_deg - end.longitude_deg) < 1e-4;
    };
    const std::string refused =
        "the runway YSBK 29C has 600 m to land on, and the aircraft needs 642 m on a wet runway: "
        "choose a longer one";
    std::size_t walked = 0;
    {
        const auto wet = told(rain, dry, true);
        check(at_near(wet) && wet->radius_m == glideslope::world::metar_radius_m &&
                  wet->contaminated.empty(),
              "the near raining, the far dry: told wet within 8 km of the near station");
        check(planner_says(wet) == refused, "and refused 29C: '" + planner_says(wet) + "'");
        ++walked;
    }
    {
        const auto wet = told(dry, rain, true);
        check(!wet, "the near dry, the far raining: told nothing wet");
        check(planner_says(wet).empty(), "and 29C taken: '" + planner_says(wet) + "'");
        ++walked;
    }
    {
        const auto wet = told(rain, rain, true);
        check(at_near(wet) && wet->radius_m == glideslope::world::metar_radius_m,
              "both raining: told wet at the near station");
        check(planner_says(wet) == refused, "and refused 29C: '" + planner_says(wet) + "'");
        ++walked;
    }
    {
        const auto wet = told(dry, dry, true);
        check(!wet, "both dry: told nothing wet");
        check(planner_says(wet).empty(), "and 29C taken: '" + planner_says(wet) + "'");
        ++walked;
    }
    {
        const auto wet = told(ice, rain, true);
        check(at_near(wet), "the near reporting ice on 29C: told of the near station");
        check(wet && wet->radius_m == 0.0, "and not the far's rain");
        check(wet && wet->contaminated.size() == 2 &&
                  std::all_of(wet->contaminated.begin(), wet->contaminated.end(),
                              [](const glideslope::world::ContaminatedRunway& c) {
                                  return c.code == glideslope::sim::most_slippery_runway;
                              }),
              "and the runway 29C/11C laid contaminated, both ends at code 1: " +
                  std::to_string(wet ? wet->contaminated.size() : 0) + " laid");
        check(glideslope::world::reported_condition(wet ? wet->contaminated
                                                        : std::vector<glideslope::world::ContaminatedRunway>{},
                                                    end) == glideslope::sim::most_slippery_runway,
              "29C is the runway reported icy");
        ++walked;
    }
    {
        const auto wet = told(rain, rain, false);
        check(!wet, "no station reported around it: told nothing wet");
        ++walked;
    }
    {
        bool threw = false;
        try {
            (void)told(rain, rain, true, 503);
        } catch (const std::exception&) {
            threw = true;
        }
        check(threw && asked.size() > 1,
              "the service not answering: thrown, after asking again: " +
                  std::to_string(asked.size()) + " requests");
        ++walked;
    }
    check(walked == 7, "seven cases of seven walked: " + std::to_string(walked));
}

// **A copilot under the stations around it is told the runway its nearest
// station reports wet** (frontend::wet_runways_nearest) - the server's
// hand-over copilot and its route check, and a player's headless copilot,
// all judge it so, as they are asked. Built so that the first slot is the
// wrong station: aviationweather.gov's answer is built here, two stations -
// YSBK 1 km north of YSBK 29C (600 m: 558 m needed dry, 642 m wet) and YSCN
// 20 km south of it - and the stations are found (world::fetch_stations_weather)
// around a place 1 km south of YSCN, so YSCN takes slot 0 (asserted). The
// aircraft is then at 29C. Five cases of five, the count asserted:
// - near rain, far dry: told wet at YSBK, refused 29C;
// - near dry, far rain: told nothing wet, 29C taken (slot 0's rain not told);
// - the near reporting ice on 29C: told the runway laid at code 1, not the
//   far's rain;
// - the same stations, judged back where they were found: told YSCN's -
//   judged where the aircraft is, not once;
// - no stations: told of none, and nothing wet.
GLIDESLOPE_TEST(a_copilot_under_the_stations_around_it_is_told_the_runway_its_nearest_station_reports_wet) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    glideslope::world::RunwayEnd end;
    end.airport = "YSBK";
    end.ident = "29C";
    end.latitude_deg = -33.9268;
    end.longitude_deg = 150.996002;
    end.elevation_ft = 26;
    end.heading_deg = 285;
    end.length_m = 600;
    glideslope::world::RunwayEnd other = end;
    other.ident = "11C";
    other.heading_deg = 105;
    other.latitude_deg = end.latitude_deg + 0.0013966;
    other.longitude_deg = end.longitude_deg - 0.006284;
    const std::vector<glideslope::world::RunwayEnd> all{end, other};
    const double near_lat = end.latitude_deg + 1000.0 / 111195.0;
    const double far_lat = end.latitude_deg - 20000.0 / 111195.0;
    const double found_lat = far_lat - 1000.0 / 111195.0;
    const auto station = [](const std::string& id, const std::string& metar, double lat,
                            double lon) {
        return "{\"icaoId\":\"" + id + "\",\"rawOb\":\"" + metar +
               "\",\"lat\":" + std::to_string(lat) + ",\"lon\":" + std::to_string(lon) +
               ",\"elev\":8}";
    };
    const std::string rain = " 100600Z 29012KT 6000 -RA BKN015 14/12 Q1012";
    const std::string dry = " 100600Z 29012KT 9999 FEW030 14/08 Q1012";
    const std::string ice = " 100600Z 29012KT 9999 FEW030 01/M02 Q1012 R29C/7900//";
    // The stations found around the place south of YSCN, in their slots, as
    // the server (and the client on her own) holds them - runways laid.
    const auto flown = [&](const std::string& near_metar, const std::string& far_metar,
                           bool reported) {
        const std::string body =
            reported ? "[" + station("YSBK", "METAR YSBK" + near_metar, near_lat,
                                     end.longitude_deg) +
                           "," +
                           station("YSCN", "METAR YSCN" + far_metar, far_lat,
                                   end.longitude_deg) +
                           "]"
                     : "[]";
        const glideslope::world::Fetch fetch = [&body](const std::string& url) {
            glideslope::platform::HttpResponse r;
            r.status = 404;
            if (url.find("/api/data/metar?bbox=") != std::string::npos) {
                r.status = 200;
                r.body.assign(body.begin(), body.end());
            }
            return r;
        };
        auto slots = std::make_shared<glideslope::world::StationSlots>(nullptr);
        if (!reported) {
            // None answering, none found (fetch_stations_weather throws,
            // and the slots stay empty): the slots as a server with none.
            return slots;
        }
        glideslope::world::StationsFound found = glideslope::world::fetch_stations_weather(
            {{found_lat, end.longitude_deg}}, "2026-09-17T06:00", fetch, {},
            std::chrono::milliseconds(1));
        for (glideslope::world::WeatherReport& r : found.stations) {
            r.contaminated = glideslope::world::contaminated_runways(
                r.surface.metar, glideslope::world::runways_at(all, r.surface.metar.station));
        }
        for (glideslope::world::SlotChange& c :
             glideslope::world::slot_changes(*slots, std::move(found.stations))) {
            slots->set(c.slot, std::move(c.report), 0.0, 0.0, 0.0);
        }
        check(slots->slots().size() == 2 && slots->slots()[0] &&
                  slots->slots()[0]->report().surface.metar.station == "YSCN",
              "the far station, YSCN, in slot 0, and two slots");
        return slots;
    };
    const auto told = [](const glideslope::world::StationSlots& slots, double lat, double lon) {
        std::vector<const glideslope::world::WeatherReport*> reports;
        for (const auto& slot : slots.slots()) {
            reports.push_back(slot ? &slot->report() : nullptr);
        }
        return glideslope::frontend::wet_runways_nearest(reports, lat, lon);
    };
    glideslope::sim::FlightPlan land;
    land.aircraft = "c172p";
    glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
    r.name = "YSBK_29C";
    land.landing = r;
    const auto copilot_says = [&](const std::optional<glideslope::world::WetRunways>& wet) {
        const glideslope::copilot::Brief b = glideslope::frontend::brief_for(data, "c172p");
        return glideslope::copilot::landing_refusal(b.approach_kts, b.landing_need_m,
                                                    b.wet_landing_need_m, b.landing_distance_m,
                                                    b.reverse_thrust, wet, land, {end});
    };
    const std::string refused =
        "the runway YSBK 29C has 600 m to land on, and the aircraft needs 642 m on a wet runway: "
        "choose a longer one";
    std::size_t walked = 0;
    {
        const auto found = told(*flown(rain, dry, true), end.latitude_deg, end.longitude_deg);
        check(found.station == "YSBK", "the near raining: told by YSBK, the nearest: '" +
                                           found.station + "'");
        check(found.wet && std::abs(found.wet->latitude_deg - near_lat) < 1e-4 &&
                  found.wet->radius_m == glideslope::world::metar_radius_m,
              "and told wet within 8 km of YSBK");
        check(copilot_says(found.wet) == refused,
              "and refused 29C: '" + copilot_says(found.wet) + "'");
        ++walked;
    }
    {
        const auto found = told(*flown(dry, rain, true), end.latitude_deg, end.longitude_deg);
        check(found.station == "YSBK" && !found.wet,
              "the near dry, slot 0's YSCN raining: told nothing wet, by YSBK: '" +
                  found.station + "'");
        check(copilot_says(found.wet).empty(),
              "and 29C taken: '" + copilot_says(found.wet) + "'");
        ++walked;
    }
    {
        const auto found = told(*flown(ice, rain, true), end.latitude_deg, end.longitude_deg);
        check(found.station == "YSBK" && found.wet && found.wet->radius_m == 0.0,
              "the near reporting ice: told by YSBK, and not YSCN's rain");
        check(found.wet && found.wet->contaminated.size() == 2 &&
                  glideslope::world::reported_condition(found.wet->contaminated, end) ==
                      glideslope::sim::most_slippery_runway,
              "and 29C laid at code 1, both its ends");
        ++walked;
    }
    {
        const auto found = told(*flown(rain, dry, true), found_lat, end.longitude_deg);
        check(found.station == "YSCN" && !found.wet,
              "the same stations judged where they were found: told YSCN's, nothing wet: '" +
                  found.station + "'");
        ++walked;
    }
    {
        const auto found = told(*flown(rain, rain, false), end.latitude_deg, end.longitude_deg);
        check(found.station.empty() && !found.wet, "no stations: told of none, nothing wet");
        ++walked;
    }
    check(walked == 5, "five cases of five walked: " + std::to_string(walked));
}

// **Every aircraft on every runway condition code, through the one landing
// check the copilot and the planner both ask** (copilot::landing_refusal):
// a runway reported - from its other end, as a runway-state group lays it -
// at code 0, nil braking, is refused at 20 km long; at 6 it needs the dry
// need, at 5 the wet; and at 4 to 1 her unfactored dry landing distance
// times AC 91-79B's table 3-1 factor for the code - its "Turbojet, With
// Reverse" row for the five airliners that reverse on a slippery runway,
// its "No Reverse" (and "Reciprocating") row for the rest, the figures
// written here from the table - or the wet need where that is more. A
// runway a metre short of each need is refused, saying the code, and one a
// metre over is taken, by both. The space: the 14 aircraft with a landing
// distance times the 7 codes, 98 judgements, each counted; the two without
// one (the F-22A and the flying boat) are named, and refused only nil.
GLIDESLOPE_TEST(
    every_aircraft_is_refused_a_runway_reported_at_nil_braking_and_sized_by_ac_91_79b_on_every_other_code) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const auto catalogue = glideslope::sim::read_catalogue(data);
    constexpr std::size_t aircraft = 16;
    constexpr int codes = 7;
    check(catalogue.size() == aircraft,
          "the catalogue holds " + std::to_string(catalogue.size()) + " aircraft");
    // AC 91-79B (28 August 2023) table 3-1, codes 6 down to 1, code 5's the
    // smooth runway's.
    const double no_reverse[] = {1.67, 2.6, 2.8, 3.2, 4.0, 5.1};
    const double with_reverse[] = {1.67, 2.2, 2.3, 2.5, 2.9, 3.4};
    const std::vector<std::string> reversing{"737-300", "747-400", "787-8", "a320",
                                             "a380"};
    const std::vector<std::string> unpublished{"short_s23"};
    for (int code = 1; code <= 6; ++code) {
        const auto at = static_cast<std::size_t>(6 - code);
        check(glideslope::world::landing_distance_factor(code, false) ==
                      no_reverse[at] &&
                  glideslope::world::landing_distance_factor(code, true) ==
                      with_reverse[at],
              "code " + std::to_string(code) + "'s factors are table 3-1's");
    }
    check(!glideslope::world::landing_distance_factor(0, false) &&
              !glideslope::world::landing_distance_factor(0, true) &&
              !glideslope::world::landing_distance_factor(7, false) &&
              !glideslope::world::landing_distance_factor(-1, true),
          "nil braking, code 0, and codes that are none, have no factor");

    const auto runway = [](double length_m) {
        glideslope::world::RunwayEnd end;
        end.airport = "SYNTH";
        end.ident = "09";
        end.elevation_ft = 0.0;
        end.heading_deg = 90.0;
        end.length_m = length_m;
        return end;
    };
    const auto landing_on = [](const glideslope::world::RunwayEnd& end) {
        glideslope::sim::FlightPlan plan;
        glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
        r.name = "SYNTH_09";
        plan.landing = r;
        return plan;
    };
    // **Reported from its other end**: the 27 end of the same runway, its
    // threshold `length_m` east on the equator.
    const auto reported = [](const glideslope::world::RunwayEnd& end, int code) {
        glideslope::world::ContaminatedRunway c;
        c.end = end;
        c.end.ident = "27";
        c.end.longitude_deg = end.length_m / 111319.49;
        c.end.heading_deg = 270.0;
        c.code = code;
        glideslope::world::WetRunways w;
        w.contaminated = {c};
        return w;
    };
    std::size_t judged = 0;
    std::vector<std::string> without;
    std::vector<std::string> reversed;
    for (const auto& entry : catalogue) {
        const glideslope::copilot::Brief brief =
            glideslope::frontend::brief_for(data, entry.id);
        if (brief.reverse_thrust) {
            reversed.push_back(entry.id);
        }
        const auto both = [&](const glideslope::world::RunwayEnd& end, int code) {
            const glideslope::world::WetRunways told = reported(end, code);
            const glideslope::copilot::PlanRequest request =
                glideslope::frontend::plan_request_for(data, entry.id, told);
            // An approach speed to land at, whatever it is: what is asked
            // here is the runway.
            const std::string copilot = glideslope::copilot::landing_refusal(
                100.0, brief.landing_need_m, brief.wet_landing_need_m,
                brief.landing_distance_m, brief.reverse_thrust, told, landing_on(end),
                {end});
            const std::string planner = glideslope::copilot::landing_refusal(
                100.0, request.landing_need_m, request.wet_landing_need_m,
                request.landing_distance_m, request.reverse_thrust, request.wet_runways,
                landing_on(end), {end});
            check(copilot == planner,
                  entry.id + ": the copilot and the planner judge alike: \"" + copilot +
                      "\" and \"" + planner + "\"");
            return copilot;
        };
        const std::string nil = both(runway(20000.0), 0);
        const bool nil_refused =
            nil.find("nil braking, and is closed") != std::string::npos;
        check(nil_refused,
              entry.id + " is refused 20 km of runway at nil braking: \"" + nil + "\"");
        if (brief.landing_need_m <= 0.0) {
            without.push_back(entry.id);
            for (int code = 1; code <= 6; ++code) {
                const std::string why = both(runway(10.0), code);
                check(why.empty(), entry.id +
                                       " publishes no landing distance and is refused "
                                       "nothing for length at code " +
                                       std::to_string(code) + ": \"" + why + "\"");
            }
            continue;
        }
        // Code 0, counted only as refused.
        judged += nil_refused ? 1U : 0U;
        const glideslope::sim::PublishedFigures f =
            glideslope::sim::read_published_figures(data / "figures" /
                                                    (entry.model + ".xml"));
        check(brief.landing_distance_m > 0.0 &&
                  brief.landing_distance_m < brief.landing_need_m + 1e-9 &&
                  brief.landing_distance_m == f.landing_distance_m,
              entry.id + "'s unfactored distance " +
                  std::to_string(brief.landing_distance_m) +
                  " m is her figures', and no more than her need");
        for (int code = 1; code <= 6; ++code) {
            const auto at = static_cast<std::size_t>(6 - code);
            const double factor =
                brief.reverse_thrust ? with_reverse[at] : no_reverse[at];
            const double need_m = code == 6 ? brief.landing_need_m
                                  : code == 5
                                      ? brief.wet_landing_need_m
                                      : std::max(brief.wet_landing_need_m,
                                                 brief.landing_distance_m * factor);
            const std::string said =
                code == 6   ? " m: choose"
                : code == 5 ? " m on a wet runway: choose"
                            : " m on a runway reported at runway condition "
                              "code " +
                                  std::to_string(code) + ": choose";
            const std::string short_why = both(runway(need_m - 1.0), code);
            const std::string long_why = both(runway(need_m + 1.0), code);
            const bool ok =
                short_why.find("to land on, and the aircraft needs " +
                               std::to_string(static_cast<long>(std::ceil(need_m))) +
                               said) != std::string::npos &&
                long_why.empty();
            check(ok, entry.id + " at code " + std::to_string(code) + " needs " +
                          std::to_string(need_m) + " m: a metre short \"" + short_why +
                          "\", a metre over \"" + long_why + "\"");
            judged += ok ? 1U : 0U;
        }
    }
    check(without == unpublished,
          "the aircraft with no landing distance is the one named");
    std::sort(reversed.begin(), reversed.end());
    check(reversed == reversing,
          "the aircraft briefed to reverse are the five airliners");
    const std::size_t space =
        (aircraft - unpublished.size()) * static_cast<std::size_t>(codes);
    check(judged == space, std::to_string(judged) + " of " + std::to_string(space) +
                               " aircraft and codes judged as table 3-1 sizes them");
}

// **A session whose METAR reports a runway icy refuses a landing on it that
// would be taken wet**, through what the server and the clients tell their
// copilots and planners: the METAR's runway-state group R29C/7901// (ice, over
// half the runway) laid on the station's runway as the server lays it
// (world::contaminated_runways), read by `frontend::wet_runways` - though
// nothing falls, so no runway is wet by the weather - into the copilot's
// Situation and the planner's request. A C172P needs 642 m wet, and on ice
// 1,990: 1,280 ft unfactored, times AC 91-79B's 5.1 for code 1. On 1,000 m
// she is refused both ways, saying so; the same METAR without the group
// takes it.
GLIDESLOPE_TEST(
    a_session_whose_metar_reports_a_runway_icy_refuses_a_landing_on_it_long_enough_wet) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const glideslope::copilot::Brief brief =
        glideslope::frontend::brief_for(data, "c172p");
    glideslope::world::RunwayEnd end;
    end.airport = "YSBK";
    end.ident = "29C";
    end.latitude_deg = -33.9268;
    end.longitude_deg = 150.996002;
    end.elevation_ft = 26;
    end.heading_deg = 285;
    end.length_m = 1000;
    const auto session = [&](const std::string& metar) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = end.latitude_deg;
        r.surface.longitude_deg = end.longitude_deg;
        r.contaminated =
            glideslope::world::contaminated_runways(r.surface.metar, {end});
        return r;
    };
    const glideslope::world::WeatherReport icy =
        session("METAR YSBK 100600Z 29012KT 9999 FEW030 M02/M04 Q1012 R29C/7901//");
    const glideslope::world::WeatherReport clear =
        session("METAR YSBK 100600Z 29012KT 9999 FEW030 M02/M04 Q1012");
    const auto told = glideslope::frontend::wet_runways(&icy);
    check(told && told->radius_m == 0.0 && told->contaminated.size() == 1 &&
              told->contaminated[0].code == 1 &&
              !glideslope::frontend::wet_runways(&clear),
          "the icy runway is told, at code 1, and no runway is wet by the weather");
    check(end.length_m > brief.wet_landing_need_m,
          "the runway is long enough wet: " + std::to_string(brief.wet_landing_need_m) +
              " m");

    glideslope::copilot::Change land;
    land.keep = false;
    land.plan.aircraft = "c172p";
    glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
    r.name = "YSBK_29C";
    land.plan.landing = r;
    const auto copilot_says = [&](const glideslope::world::WeatherReport& weather) {
        glideslope::copilot::Situation now;
        now.latitude_deg = -33.92;
        now.longitude_deg = 151.02;
        now.altitude_ft = 1500;
        now.ground_ft = 20;
        now.heading_deg = 285;
        now.airspeed_kts = 90;
        now.fields = {end};
        now.wet_runways = glideslope::frontend::wet_runways(&weather);
        return glideslope::copilot::change_refusal(brief, now, land);
    };
    const auto planner_says = [&](const glideslope::world::WeatherReport& weather) {
        const glideslope::copilot::PlanRequest request =
            glideslope::frontend::plan_request_for(
                data, "c172p", glideslope::frontend::wet_runways(&weather));
        return glideslope::copilot::landing_refusal(
            request.approach_kts, request.landing_need_m, request.wet_landing_need_m,
            request.landing_distance_m, request.reverse_thrust, request.wet_runways,
            land.plan, {end});
    };
    const std::string meant =
        "the runway YSBK 29C has 1000 m to land on, and the aircraft needs "
        "1990 m on a runway reported at runway condition code 1: choose a "
        "longer one";
    const std::string copilot = copilot_says(icy);
    const std::string planner = planner_says(icy);
    check(copilot == meant && planner == meant,
          "on ice the copilot and the planner refuse it as '" + meant + "': '" +
              copilot + "' and '" + planner + "'");
    check(copilot_says(clear).empty() && planner_says(clear).empty(),
          "with no runway reported, it is taken: '" + copilot_says(clear) + "' and '" +
              planner_says(clear) + "'");
}

// **A copilot and a planner are told a runway is reported icy before they
// choose it**, with the metres it has to land on and what the aircraft
// needs there: the same session as above, the runway's line followed, in
// the copilot's situation and the planner's request, by "reported at runway
// condition code 1, braking action poor, 1000 m to land on, the aircraft
// needs 1990 m: too short" - and, with no group, by "dry" and her dry need.
GLIDESLOPE_TEST(a_copilot_and_a_planner_are_told_a_runway_is_reported_icy_and_what_the_aircraft_needs_on_it) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const glideslope::copilot::Brief brief =
        glideslope::frontend::brief_for(data, "c172p");
    glideslope::world::RunwayEnd end;
    end.airport = "YSBK";
    end.ident = "29C";
    end.latitude_deg = -33.9268;
    end.longitude_deg = 150.996002;
    end.elevation_ft = 26;
    end.heading_deg = 285;
    end.length_m = 1000;
    const auto session = [&](const std::string& metar) {
        glideslope::world::WeatherReport r;
        r.surface.metar = glideslope::world::parse_metar(metar);
        r.surface.latitude_deg = end.latitude_deg;
        r.surface.longitude_deg = end.longitude_deg;
        r.contaminated =
            glideslope::world::contaminated_runways(r.surface.metar, {end});
        return r;
    };
    const glideslope::world::WeatherReport icy =
        session("METAR YSBK 100600Z 29012KT 9999 FEW030 M02/M04 Q1012 R29C/7901//");
    const glideslope::world::WeatherReport clear =
        session("METAR YSBK 100600Z 29012KT 9999 FEW030 M02/M04 Q1012");
    const auto copilot_told = [&](const glideslope::world::WeatherReport& weather) {
        glideslope::copilot::Situation now;
        now.latitude_deg = -33.92;
        now.longitude_deg = 151.02;
        now.altitude_ft = 1500;
        now.ground_ft = 20;
        now.heading_deg = 285;
        now.airspeed_kts = 90;
        now.event = "it was engaged";
        now.fields = {end};
        now.wet_runways = glideslope::frontend::wet_runways(&weather);
        return glideslope::copilot::situation_text(brief, now);
    };
    const auto planner_told = [&](const glideslope::world::WeatherReport& weather) {
        glideslope::copilot::PlanRequest request = glideslope::frontend::plan_request_for(
            data, "c172p", glideslope::frontend::wet_runways(&weather));
        request.airport = "YSBK";
        request.runways = {end};
        request.fields = {end};
        request.command = "fly a circuit and land";
        return glideslope::copilot::planning_request(request);
    };
    const std::string on_ice = "; reported at runway condition code 1, braking action poor, "
                               "1000 m to land on, the aircraft needs 1990 m: too short\n";
    const std::string dry =
        "; dry, 1000 m to land on, the aircraft needs " +
        std::to_string(static_cast<long>(std::ceil(brief.landing_need_m))) + " m\n";
    const std::string line = "YSBK " + glideslope::copilot::runway_line(end);
    // The runway's line, and on the same line, ending it, `after`.
    const auto said = [&](const std::string& text, const std::string& after) {
        const auto at = text.find(line);
        const auto ends = text.find('\n', at);
        return at != std::string::npos && ends != std::string::npos &&
               text.compare(ends + 1 - after.size(), after.size(), after) == 0;
    };
    const std::string copilot_icy = copilot_told(icy);
    const std::string planner_icy = planner_told(icy);
    check(said(copilot_icy, on_ice) && said(planner_icy, on_ice),
          "on ice both are told '" + on_ice + "':\n" + copilot_icy + "\n" + planner_icy);
    const std::string copilot_clear = copilot_told(clear);
    const std::string planner_clear = planner_told(clear);
    check(said(copilot_clear, dry) && said(planner_clear, dry),
          "with no group both are told '" + dry + "':\n" + copilot_clear + "\n" +
              planner_clear);
}

// **What every aircraft is told of a runway, on every condition, is what its
// landing there is judged by** (copilot::runway_told against
// copilot::landing_refusal): on a runway reported - from its other end - at
// each code 0 to 6, and unreported, dry and wet by the weather, a metre
// short of the need landing_refusal sizes and a metre over, "too short" is
// said exactly where the landing is refused for length, the need said is
// the one refused by, the condition is the code's braking action (the FAA's
// Runway Condition Assessment Matrix, AC 91-79B), code 0 is said closed,
// and the metres to land on are the runway's less its displaced threshold
// (200 m here). One with no approach speed (none in the catalogue since
// 2026-11-02: the F-22A's brief with hers taken out) is told she does not
// land, and the one with no need (the flying boat) is told none.
// The space: 16 aircraft and that one, times 9 conditions times 2 lengths,
// 306, each counted.
GLIDESLOPE_TEST(every_aircraft_is_told_each_runways_condition_landing_length_and_need_as_its_landing_is_judged) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    const auto catalogue = glideslope::sim::read_catalogue(data);
    constexpr std::size_t aircraft = 16;
    constexpr std::size_t conditions = 9; // codes 0 to 6, and dry and wet unreported
    constexpr std::size_t lengths = 2;
    check(catalogue.size() == aircraft,
          "the catalogue holds " + std::to_string(catalogue.size()) + " aircraft");
    const std::vector<std::string> braking{"nil",    "poor",           "medium to poor",
                                           "medium", "good to medium", "good"};
    constexpr double displaced_m = 200.0;
    const auto runway = [](double landing_m) {
        glideslope::world::RunwayEnd end;
        end.airport = "SYNTH";
        end.ident = "09";
        end.elevation_ft = 0.0;
        end.heading_deg = 90.0;
        end.length_m = landing_m + displaced_m;
        end.displaced_m = displaced_m;
        return end;
    };
    const auto landing_on = [](const glideslope::world::RunwayEnd& end) {
        glideslope::sim::FlightPlan plan;
        glideslope::sim::Runway r = glideslope::world::as_runway(end, end.elevation_ft);
        r.name = "SYNTH_09";
        plan.landing = r;
        return plan;
    };
    // Conditions 0 to 6 are codes reported from the other end; 7 is
    // unreported and dry; 8 unreported and wet by the weather, the station
    // on the runway.
    const auto weather = [](const glideslope::world::RunwayEnd& end, int condition) {
        glideslope::world::WetRunways w;
        if (condition <= 6) {
            glideslope::world::ContaminatedRunway c;
            c.end = end;
            c.end.ident = "27";
            c.end.longitude_deg = end.length_m / 111319.49;
            c.end.heading_deg = 270.0;
            c.code = condition;
            w.contaminated = {c};
        } else if (condition == 8) {
            w.radius_m = 10000.0;
        }
        return w;
    };
    const std::string needs = "and the aircraft needs ";
    std::size_t walked = 0;
    std::vector<std::string> not_landing;
    std::vector<std::string> needless;
    // Every aircraft in the catalogue, and one more: no aircraft has been
    // without an approach speed since the F-22A's stall was measured from her
    // model (2026-11-02), so the F-22A's own brief with its approach speed
    // taken out is walked as the one that does not land.
    std::vector<std::pair<std::string, glideslope::copilot::Brief>> briefed;
    for (const auto& entry : catalogue) {
        briefed.emplace_back(entry.id, glideslope::frontend::brief_for(data, entry.id));
    }
    {
        glideslope::copilot::Brief without = glideslope::frontend::brief_for(data, "f22");
        without.approach_kts = 0.0;
        briefed.emplace_back("f22 with no approach speed", without);
    }
    for (const auto& [id, brief] : briefed) {
        if (brief.approach_kts <= 0.0) {
            not_landing.push_back(id);
        } else if (brief.landing_need_m <= 0.0) {
            needless.push_back(id);
        }
        for (int condition = 0; condition <= 8; ++condition) {
            const int code = condition <= 6 ? condition : condition == 7 ? 6 : 5;
            const auto judged = [&](const glideslope::world::RunwayEnd& end) {
                return glideslope::copilot::landing_refusal(
                    100.0, brief.landing_need_m, brief.wet_landing_need_m,
                    brief.landing_distance_m, brief.reverse_thrust, weather(end, condition),
                    landing_on(end), {end});
            };
            // The need, from the refusal of a 10 m runway: none where it is
            // taken (no need) or closed.
            const std::string ten = judged(runway(10.0));
            const auto from = ten.find(needs);
            const long need_m =
                from == std::string::npos ? 0 : std::stol(ten.substr(from + needs.size()));
            for (const long over : {-1L, 1L}) {
                const long landing_m = std::max(need_m + over, 1L);
                const glideslope::world::RunwayEnd end =
                    runway(static_cast<double>(landing_m));
                const std::string why = judged(end);
                const std::string told = glideslope::copilot::runway_told(
                    brief.approach_kts, brief.landing_need_m, brief.wet_landing_need_m,
                    brief.landing_distance_m, brief.reverse_thrust, weather(end, condition),
                    end);
                std::string meant = "; ";
                if (condition <= 5) {
                    meant += "reported at runway condition code " + std::to_string(code) +
                             ", braking action " + braking[static_cast<std::size_t>(code)];
                } else {
                    meant += code == 5 ? "wet" : "dry";
                }
                if (code == 0) {
                    meant += ": closed";
                } else {
                    meant += ", " + std::to_string(landing_m) + " m to land on";
                    if (brief.approach_kts <= 0.0) {
                        meant += ", and the aircraft does not land";
                    } else if (need_m > 0) {
                        meant += ", the aircraft needs " + std::to_string(need_m) + " m";
                        if (over < 0) {
                            meant += ": too short";
                        }
                    }
                }
                const bool refused_for_length = why.find(needs) != std::string::npos;
                // One that does not land is never told "too short".
                const bool lands = brief.approach_kts > 0.0;
                const bool ok =
                    told == meant &&
                    (told.find("too short") != std::string::npos) ==
                        (lands && refused_for_length) &&
                    refused_for_length == (code != 0 && need_m > 0 && over < 0);
                check(ok, id + " at condition " + std::to_string(condition) + ", " +
                              std::to_string(landing_m) + " m: told \"" + told +
                              "\", meant \"" + meant + "\", judged \"" + why + "\"");
                walked += ok ? 1U : 0U;
            }
        }
    }
    check(not_landing == std::vector<std::string>{"f22 with no approach speed"},
          "the one with no approach speed is the F-22A's brief with it taken out");
    check(needless == std::vector<std::string>{"short_s23"},
          "the landing aircraft with no need is the flying boat");
    const std::size_t space = (aircraft + 1) * conditions * lengths;
    check(walked == space, std::to_string(walked) + " of " + std::to_string(space) +
                               " runways told as their landings are judged");
}

// **Only an aircraft with a lift system has a weight she hovers at, and it
// is her model's own**: every aircraft in the catalogue, loaded, has a lift
// system exactly where sim::hover_most_lbs reads one from her model's file,
// and there it is her model's `fcs/stovl-hover-most-lbs` to the pound; her
// loadings at or under it, lightest first, are the ones her figures name
// that light (sim::hover_loadings) - the F-35B's `vertical_landing` and
// `combat` - and every other aircraft has none. All sixteen, counted.
GLIDESLOPE_TEST(only_an_aircraft_with_a_lift_system_has_a_weight_she_hovers_at_and_it_is_her_models_own) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    std::size_t walked = 0;
    std::size_t hovering = 0;
    for (const glideslope::sim::CatalogueEntry& e : glideslope::sim::read_catalogue(data)) {
        const glideslope::sim::Aircraft a(data / "jsbsim", e.model);
        const std::optional<double> most = glideslope::sim::hover_most_lbs(data, e.model);
        const auto light = glideslope::sim::hover_loadings(data, e.model);
        check(most.has_value() == a.has_lift_system(),
              e.id + ": a hover weight read " + (most ? "" : "not ") + "where her model has " +
                  (a.has_lift_system() ? "a" : "no") + " lift system");
        if (most) {
            ++hovering;
            check(*most == a.property("fcs/stovl-hover-most-lbs"),
                  e.id + ": her hover weight read, " + std::to_string(*most) +
                      " lb, is her model's " +
                      std::to_string(a.property("fcs/stovl-hover-most-lbs")));
            check(light.size() == 2 && light[0].first == "vertical_landing" &&
                      light[0].second == 37530.0 && light[1].first == "combat" &&
                      light[1].second == 39750.0 && light[1].second <= *most,
                  e.id + ": her loadings light enough to hover are vertical_landing and combat, "
                         "lightest first");
        } else {
            check(light.empty(), e.id + ": no loading of hers is said to hover");
        }
        ++walked;
    }
    check(walked == 16 && hovering == 1,
          "all 16 aircraft walked, 1 with a lift system: " + std::to_string(walked) + " and " +
              std::to_string(hovering));
}

namespace {

// The F-35B's request, from her data, at Sydney: the runways the Cessna's
// planner test is given, and her own speeds and loadings.
glideslope::copilot::PlanRequest f35b_at_sydney(const std::string& command) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    glideslope::copilot::PlanRequest r =
        glideslope::frontend::plan_request_for(data, "f35b", std::nullopt);
    const glideslope::copilot::PlanRequest cessna = sydney(command);
    r.command = command;
    r.airport = cessna.airport;
    r.runways = cessna.runways;
    return r;
}

// An airspeed every plan and route may fly her at: between her slowest and
// fastest, whole.
double f35b_plannable_kts(const glideslope::copilot::PlanRequest& r) {
    return std::round(0.5 * (glideslope::copilot::slowest_planned_kts(r) +
                             glideslope::copilot::fastest_planned_kts(r)));
}

} // namespace

// **Only an aircraft that hovers is told of a vertical landing**, by the
// planner and the copilot alike: every aircraft's request and situation,
// from its own data, says `land_vertically` exactly where she has a lift
// system - so that what every other aircraft is asked, and every recording
// of it, is as it was. The F-35B's request names the loadings she hovers
// at, with what each weighs; her copilot is told she may land vertically at
// a weight she hovers at, that she cannot past it, and that she is not where
// her weight is not known - three ways, each read. All sixteen, counted.
GLIDESLOPE_TEST(only_an_aircraft_that_hovers_is_told_of_a_vertical_landing_by_the_planner_and_the_copilot) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    std::size_t walked = 0;
    for (const glideslope::sim::CatalogueEntry& e : glideslope::sim::read_catalogue(data)) {
        auto request = glideslope::frontend::plan_request_for(data, e.id, std::nullopt);
        const auto cessna = sydney("take off and land vertically in Centennial Park");
        request.command = cessna.command;
        request.airport = cessna.airport;
        request.runways = cessna.runways;
        const std::string asked = glideslope::copilot::planning_request(request);
        auto brief = glideslope::frontend::brief_for(data, e.id);
        brief.task = "land vertically in Centennial Park";
        auto now = off_bondi(true);
        now.weight_lbs = 37530.0;
        const std::string told = glideslope::copilot::situation_text(brief, now);
        const bool hovers = e.id == "f35b";
        check((asked.find("land_vertically") != std::string::npos) == hovers &&
                  (told.find("land_vertically") != std::string::npos) == hovers,
              e.id + (hovers ? " is" : " is not") + " told of a vertical landing:\n" + asked +
                  "\n" + told);
        if (hovers) {
            check(asked.find("vertical_landing, 37530 lb, combat, 39750 lb") != std::string::npos &&
                      asked.find("loading NAME") != std::string::npos,
                  "the F-35B's planner is told the loadings she hovers at:\n" + asked);
            check(told.find("It can land vertically now") != std::string::npos &&
                      told.find("it weighs 37530 lb, and hovers at up to 39837 lb") !=
                          std::string::npos,
                  "her copilot is told she may land vertically at 37,530 lb:\n" + told);
            now.weight_lbs = 45000.0;
            const std::string heavy = glideslope::copilot::situation_text(brief, now);
            check(heavy.find("It cannot land vertically now: it weighs 45000 lb") !=
                          std::string::npos &&
                      heavy.find("land_vertically") == std::string::npos,
                  "and that she cannot at 45,000 lb:\n" + heavy);
            now.weight_lbs.reset();
            const std::string unknown = glideslope::copilot::situation_text(brief, now);
            check(unknown.find("It is not landed vertically: what it weighs is not known") !=
                          std::string::npos &&
                      unknown.find("land_vertically") == std::string::npos,
                  "and that she is not with her weight unknown:\n" + unknown);
        }
        ++walked;
    }
    check(walked == 16, "all 16 aircraft walked: " + std::to_string(walked));
}

// **A plan from the ground may end landing vertically, at a loading she
// hovers at, and in no other way**: the F-35B's plan naming
// `vertical_landing` and ending on a point in Centennial Park is taken first
// time; and every way such a plan is refused is told back to the model and
// the plan that may be flown then taken - no loading, a loading she was not
// told of, an orbit for ever before it, a point past 200 km, the line not
// last, a landing too, and a Cessna, which has no lift system, landing
// vertically or naming a loading. Eight refusals, counted.
GLIDESLOPE_TEST(a_plan_from_the_ground_may_end_landing_vertically_only_at_a_loading_she_hovers_at) {
    const auto request = f35b_at_sydney("take off and land vertically in Centennial Park");
    const std::string kts = std::to_string(static_cast<int>(f35b_plannable_kts(request)));
    const std::string head = "aircraft f35b\nloading vertical_landing\n"
                             "runway 34L -33.964298 151.181000 14 348 3962\ntakeoff 1000\n";
    const std::string to_park = "waypoint MOORE_PARK -33.8950 151.2200 1500 " + kts + "\n";
    const std::string pad = "land_vertically CENTENNIAL_PARK -33.8980 151.2330 30\n";
    const std::string good = head + to_park + pad;
    Scripted first_time({good});
    const auto planned = glideslope::copilot::plan_from_words(first_time, request);
    check(planned.attempts == 1 && planned.plan.vertical_landing &&
              planned.plan.vertical_landing->name == "CENTENNIAL_PARK" &&
              planned.plan.vertical_landing->hover_s == 30.0 &&
              planned.plan.loading == "vertical_landing",
          "a plan landing vertically at a loading she hovers at is taken, first time");

    const auto cessna = sydney("take off and land vertically in Centennial Park");
    const std::string cessna_head = "aircraft c172p\n"
                                    "runway 34L -33.964298 151.181000 14 348 3962\n"
                                    "takeoff 800\n";
    const std::string cessna_leg = "waypoint MOORE_PARK -33.8950 151.2200 1500 90\n";
    struct Refusal {
        const glideslope::copilot::PlanRequest* request;
        std::string plan;
        std::string then;
        std::string says;
    };
    const std::string unloaded = "aircraft f35b\n"
                                 "runway 34L -33.964298 151.181000 14 348 3962\ntakeoff 1000\n";
    const std::vector<Refusal> refusals{
        {&request, unloaded + to_park + pad, good, "names a loading it hovers at"},
        {&request,
         "aircraft f35b\nloading full\nrunway 34L -33.964298 151.181000 14 348 3962\n"
         "takeoff 1000\n" + to_park + pad,
         good, "the loading full is not one it was told"},
        {&request,
         head + "orbit ROUND -33.8950 151.2200 10000 1500 " + kts + " 0 left\n" + pad, good,
         "goes round for ever"},
        {&request, head + to_park + "land_vertically FAR -35.9 151.2 30\n", good,
         "km away, more than 200"},
        {&request, head + pad + to_park, good, "`land_vertically` is the last line"},
        {&request, head + to_park + pad + "land YSSY_16R -33.929401 151.171997 8 168 3962\n",
         good, "`land_vertically` is the last line"},
        {&cessna, cessna_head + cessna_leg + pad, cessna_head + cessna_leg, "no lift system"},
        {&cessna,
         "aircraft c172p\nloading vertical_landing\n"
         "runway 34L -33.964298 151.181000 14 348 3962\ntakeoff 800\n" + cessna_leg,
         cessna_head + cessna_leg, "not one it was told"},
    };
    std::size_t covered = 0;
    for (const Refusal& r : refusals) {
        Scripted model({r.plan, r.then});
        const auto then = glideslope::copilot::plan_from_words(model, *r.request);
        check(then.attempts == 2 && then.refused.size() == 1 &&
                  then.refused[0].find(r.says) != std::string::npos,
              "\"" + r.plan + "\" is refused, saying \"" + r.says + "\": " +
                  (then.refused.empty() ? std::string("it was taken") : then.refused[0]));
        check(model.conversations.size() == 2 &&
                  model.conversations[1][2].text.find(r.says) != std::string::npos,
              "and the refusal is told back to the model: " + r.says);
        ++covered;
    }
    check(covered == 8 && refusals.size() == 8,
          "all 8 ways a plan's vertical landing is refused were tried");
}

// **A copilot's route may end landing vertically while she weighs what she
// hovers at, and in no other way**: the F-35B at 37,530 lb given a route
// ending on a point in Centennial Park flies it; and every way such a route
// is refused - too heavy to hover, her weight unknown, a glide, her engine
// stopped with no glide, an orbit for ever before it, a point past 200 km,
// the line not last, a name with a hyphen, and a Cessna, with no lift
// system - says why. Nine refusals, counted.
GLIDESLOPE_TEST(a_copilots_route_may_end_landing_vertically_only_while_she_weighs_what_she_hovers_at) {
    const auto data = std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
    auto brief = glideslope::frontend::brief_for(data, "f35b");
    brief.task = "land vertically in Centennial Park";
    const std::string kts = std::to_string(static_cast<int>(std::round(
        0.5 * (glideslope::copilot::slowest_routed_kts(brief) +
               glideslope::copilot::fastest_routed_kts(brief)))));
    auto light = off_bondi(true);
    light.weight_lbs = 37530.0;
    const std::string to_park = "waypoint MOORE_PARK -33.8950 151.2200 2000 " + kts + "\n";
    const std::string pad = "land_vertically CENTENNIAL_PARK -33.8980 151.2330 30\n";
    const auto change = glideslope::copilot::read_change(brief, light, to_park + pad);
    check(change.plan.vertical_landing && change.plan.vertical_landing->name == "CENTENNIAL_PARK" &&
              glideslope::copilot::change_refusal(brief, light, change).empty(),
          "a route ending landing vertically at 37,530 lb is flown");

    auto heavy = light;
    heavy.weight_lbs = 45000.0;
    auto unknown = light;
    unknown.weight_lbs.reset();
    auto stopped = off_bondi(false);
    stopped.weight_lbs = 37530.0;
    const auto cessna = cessna_brief();
    const auto verdict = [&](const glideslope::copilot::Brief& b,
                             const glideslope::copilot::Situation& now, const std::string& answer) {
        try {
            const auto c = glideslope::copilot::read_change(b, now, answer);
            return glideslope::copilot::change_refusal(b, now, c);
        } catch (const glideslope::sim::FlightPlanError& e) {
            return std::string(e.what());
        }
    };
    struct Refusal {
        const glideslope::copilot::Brief* brief;
        const glideslope::copilot::Situation* now;
        std::string answer;
        std::string says;
    };
    const std::vector<Refusal> refusals{
        {&brief, &heavy, to_park + pad, "more than the 39837 lb she hovers at"},
        {&brief, &unknown, to_park + pad, "what she weighs is not known"},
        {&brief, &stopped, "glide 190\n" + to_park + pad, "a glide does not land vertically"},
        {&brief, &stopped, to_park + pad, "must begin with `glide"},
        {&brief, &light,
         "orbit ROUND -33.8950 151.2200 10000 2000 " + kts + " 0 left\n" + pad,
         "goes round for ever"},
        {&brief, &light, to_park + "land_vertically FAR -35.9 151.2 30\n", "km away, more than 200"},
        {&brief, &light, pad + to_park, "`land_vertically` is the last line"},
        {&brief, &light, to_park + "land_vertically CENTENNIAL-PARK -33.8980 151.2330 30\n",
         "letters, digits and underscores"},
        {&cessna, &light, "waypoint MOORE_PARK -33.8950 151.2200 2000 90\n" + pad,
         "no lift system"},
        // An answer that is no route is told the vertical landing among the
        // lines it may be only by an aircraft that has one; a Cessna is told
        // as before, so its recordings stay matched.
        {&brief, &light, "hover here\n",
         "none of keep, glide, waypoint, orbit, land or land_vertically"},
        {&cessna, &light, "hover here\n", "none of keep, glide, waypoint, orbit or land"},
    };
    std::size_t covered = 0;
    for (const Refusal& r : refusals) {
        const std::string why = verdict(*r.brief, *r.now, r.answer);
        check(why.find(r.says) != std::string::npos,
              "\"" + r.answer + "\" is refused, saying \"" + r.says + "\": " +
                  (why.empty() ? "it was taken" : why));
        ++covered;
    }
    check(covered == 11 && refusals.size() == 11,
          "all 11 ways a route's vertical landing is refused were tried");
}
