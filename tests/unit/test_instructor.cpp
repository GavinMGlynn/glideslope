// The instructor as the simulation's (sim/instructor.hpp): every lesson there
// is begun where it begins, demonstrated by the AI pilot to an empty debrief,
// and handed over to the pilot with no step in any control.

#include "as_started.hpp"
#include "harness.hpp"

#include "frontend/lesson_test_pilot.hpp"
#include "sim/catalogue.hpp"
#include "sim/crash.hpp"
#include "sim/instructor.hpp"
#include "sim/lesson.hpp"
#include "sim/terrain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using glideslope::sim::Demonstration;
using glideslope::sim::Instructor;
using glideslope::sim::Lesson;
using glideslope::test::check;

namespace {

constexpr int steps_per_second = 120;

std::filesystem::path data() {
    return std::filesystem::path(GLIDESLOPE_TEST_DATA_DIR).parent_path();
}

glideslope::sim::Runway a_runway() {
    glideslope::sim::Runway r;
    r.name = "the runway";
    r.threshold_lat_deg = -33.9461;
    r.threshold_lon_deg = 151.1772;
    r.elevation_ft = 0.0;
    r.heading_deg = 70.0;
    r.length_m = 3000.0;
    return r;
}

// The most any control moved between two steps.
double worst_step(const glideslope::sim::Controls& was, const glideslope::sim::Controls& now) {
    const auto before = was.as_list();
    const auto after = now.as_list();
    double worst = 0.0;
    for (std::size_t i = 0; i < before.size(); ++i) {
        worst = std::max(worst, std::abs(after[i] - before[i]));
    }
    return worst;
}

// **Who demonstrates a lesson**: the first aeroplane in the roster of its
// class that can be taught it (sim::cannot_be_taught), or nothing.
std::optional<glideslope::sim::CatalogueEntry> taught_by(const Lesson& lesson) {
    for (const auto& entry : glideslope::sim::read_catalogue(data())) {
        if (entry.aircraft_class == lesson.teaches &&
            glideslope::sim::cannot_be_taught(
                lesson, glideslope::sim::lesson_speeds(data(), entry.model))
                .empty()) {
            return entry;
        }
    }
    return std::nullopt;
}

struct Shown {
    std::size_t completed = 0;
    std::size_t stages = 0;
    std::vector<std::string> debrief;
    bool handed_over = false;
    double handed_at_s = 0.0;
    double worst_to_pilot = 0.0;
    double worst_settled = 0.0;
};

// **One lesson, from its beginning to three seconds after the hand-over**,
// for at most fifteen minutes of simulated time: the pilot's hands held
// where the instructor left them at rest, nowhere near where the AI had the
// controls.
Shown show(const Lesson& lesson, const glideslope::sim::CatalogueEntry& entry) {
    Instructor instructor(
        data(), entry, lesson, a_runway(),
        std::make_shared<glideslope::sim::FunctionTerrain>(
            [](double, double) { return 0.0; },
            [water = entry.seaplane](double, double) { return water; }));
    Shown out;
    out.stages = lesson.stages.size();
    glideslope::sim::Controls last;
    bool first = true;
    std::int64_t after = -1;
    for (std::int64_t tick = 0; tick < 900 * steps_per_second; ++tick) {
        const glideslope::sim::Controls now = instructor.step();
        if (!first && instructor.handed_over_at() >= 0) {
            const double step = worst_step(last, now);
            if (instructor.handed_over_at() == tick) {
                out.worst_to_pilot = step;
            } else {
                out.worst_settled = std::max(out.worst_settled, step);
            }
        }
        first = false;
        last = now;
        if (instructor.part() == Instructor::Part::handed_over && after < 0) {
            after = tick + 3 * steps_per_second;
        }
        if (after >= 0 && tick >= after) {
            break;
        }
    }
    out.handed_over = instructor.part() == Instructor::Part::handed_over;
    out.handed_at_s =
        static_cast<double>(instructor.handed_over_at()) / static_cast<double>(steps_per_second);
    out.debrief = instructor.run().debrief_lines();
    out.completed = instructor.run().completed();
    return out;
}

// **The lessons the roster's aeroplanes are not taught, each with its
// reason.** A lesson belongs to a class and the figures to the aeroplane, so a
// class's lesson can name a figure one of its aeroplanes has not got
// (sim::cannot_be_taught). Named here so that an aeroplane quietly dropped
// from a lesson fails rather than shortens the test.
const std::map<std::string, std::string>& left_out() {
    static const std::map<std::string, std::string> named = {
        // Her take-off speeds are measured from her model, for a plan, not
        // a book's (sim::book_departure_speeds): no rotation or climbing
        // speed for a lesson.
        {"747-400 airliner-take-off", "names rotate, which she has not got"},
        {"747-400 airliner-circuit", "names rotate, which she has not got"},
        {"747-400 airliner-climb-and-descent", "names climb, which she has not got"},
        {"f22 fighter-take-off", "names rotate, which she has not got"},
        {"f22 fighter-circuit", "names climb, which she has not got"},
        {"f22 fighter-climb-and-descent", "names climb, which she has not got"},
    };
    return named;
}

std::string pair_of(const std::string& aircraft, const std::string& lesson) {
    return aircraft + " " + lesson;
}

// **The roster, by hand**: one test per aeroplane, so that they run side by
// side; the test below asserts it is the catalogue's whole roster.
const std::vector<std::string>& roster_tested() {
    static const std::vector<std::string> ids = {
        "737-300", "747-400", "787-8", "a320", "a380", "b2", "c172p", "c182",
        "f15c", "f22", "f35b", "j3cub", "learjet35a", "mosquito-fb6", "pa28", "short_s23"};
    return ids;
}

// **Every lesson of her class, demonstrated in her and handed over**, or
// left out with its reason (left_out); the two together are every lesson
// of her class, six.
void every_lesson_of_her_class(const std::string& id) {
    const double a_hands_pace = 2.0 / steps_per_second + 0.004;
    const auto entry = glideslope::sim::find_aircraft(data(), id);
    const auto speeds = glideslope::sim::lesson_speeds(data(), entry.model);
    std::size_t lessons = 0;
    std::size_t flown = 0;
    std::size_t named_out = 0;
    for (const Lesson& lesson : glideslope::sim::read_lessons(data())) {
        if (lesson.teaches != entry.aircraft_class) {
            continue;
        }
        ++lessons;
        const std::string why = glideslope::sim::cannot_be_taught(lesson, speeds);
        const auto named = left_out().find(pair_of(id, lesson.id));
        if (!why.empty()) {
            std::printf("  %-36s left out: %s\n", lesson.id.c_str(), why.c_str());
            check(named != left_out().end(),
                  id + " cannot be taught " + lesson.id + " (" + why + "), and is not named");
            named_out += named != left_out().end() ? 1U : 0U;
            continue;
        }
        check(named == left_out().end(),
              id + " is named as left out of " + lesson.id + ", and can be taught it");
        const Shown shown = show(lesson, entry);
        std::printf("  %-36s %zu/%zu stages, handed over at %.1f s, worst step "
                    "%.4f over, %.4f settled\n",
                    lesson.id.c_str(), shown.completed, shown.stages, shown.handed_at_s,
                    shown.worst_to_pilot, shown.worst_settled);
        for (const std::string& said : shown.debrief) {
            std::printf("      %s\n", said.c_str());
        }
        check(shown.completed == shown.stages,
              lesson.id + ": " + id + " flew " + std::to_string(shown.completed) + " of " +
                  std::to_string(shown.stages) + " stages");
        check(shown.debrief.empty(), lesson.id + ": " + id +
                                         " demonstrated it inside the lesson's limits, and "
                                         "said " +
                                         std::to_string(shown.debrief.size()) + " things");
        check(shown.handed_over, lesson.id + ": the controls were handed over");
        check(shown.worst_to_pilot <= a_hands_pace,
              lesson.id + ": " + id + " stepped " + std::to_string(shown.worst_to_pilot) +
                  " handing over");
        check(shown.worst_settled <= a_hands_pace,
              lesson.id + ": " + id + " moved a control " +
                  std::to_string(shown.worst_settled) + " in a step while the pilot held it");
        ++flown;
    }
    std::printf("  %s: %zu of the %zu lessons of her class demonstrated, %zu named as left "
                "out\n",
                id.c_str(), flown, lessons, named_out);
    check(lessons == 6, id + "'s class has six lessons, and has " + std::to_string(lessons));
    check(flown + named_out == lessons,
          id + ": every lesson of her class demonstrated or named: " +
              std::to_string(flown + named_out) + " of " + std::to_string(lessons));
}

} // namespace

// **Every lesson says how the instructor demonstrates it, and has an
// aeroplane to teach it.** Forty-two lessons: six exercises for each of the
// seven classes.
GLIDESLOPE_TEST(every_lesson_says_how_the_instructor_demonstrates_it_and_has_an_aeroplane_to_teach_it) {
    const auto lessons = glideslope::sim::read_lessons(data());
    std::map<std::string, std::size_t> by_exercise;
    std::size_t taught = 0;
    for (const Lesson& lesson : lessons) {
        check(lesson.demonstration.has_value(),
              lesson.id + " says how the instructor demonstrates it");
        if (!lesson.demonstration) {
            continue;
        }
        ++by_exercise[glideslope::sim::name_of(*lesson.demonstration)];
        // Its file is named for its class and its exercise.
        const std::string named = std::string(glideslope::sim::name_of(lesson.teaches)) + "-" +
                                  glideslope::sim::name_of(*lesson.demonstration);
        check(lesson.id == named, lesson.id + " is demonstrated as " + named);
        const auto entry = taught_by(lesson);
        check(entry.has_value(), lesson.id + " has an aeroplane of its class to teach it");
        taught += entry ? 1U : 0U;
    }
    std::printf("  %zu lessons, %zu with an aeroplane to teach them\n", lessons.size(), taught);
    check(lessons.size() == 42, "42 lessons, and there are " + std::to_string(lessons.size()));
    check(taught == lessons.size(), "every lesson has an aeroplane to teach it");
    check(by_exercise.size() == 6, "six exercises, and there are " +
                                       std::to_string(by_exercise.size()));
}

// **Every (lesson, aeroplane) pair**: the whole roster, each aeroplane
// taught every lesson of her class or named as left out of it, and the
// pairs counted against the lessons there are.
GLIDESLOPE_TEST(every_aeroplane_has_its_instructor_test_and_every_lesson_pair_is_flown_or_named) {
    std::set<std::string> catalogue;
    std::size_t pairs = 0;
    std::size_t taught = 0;
    const auto lessons = glideslope::sim::read_lessons(data());
    for (const auto& entry : glideslope::sim::read_catalogue(data())) {
        catalogue.insert(entry.id);
        const auto speeds = glideslope::sim::lesson_speeds(data(), entry.model);
        for (const Lesson& lesson : lessons) {
            if (lesson.teaches != entry.aircraft_class) {
                continue;
            }
            ++pairs;
            const std::string why = glideslope::sim::cannot_be_taught(lesson, speeds);
            if (why.empty()) {
                ++taught;
            } else {
                std::printf("      left out - %s: %s\n", pair_of(entry.id, lesson.id).c_str(),
                            why.c_str());
            }
        }
    }
    const std::set<std::string> tested(roster_tested().begin(), roster_tested().end());
    check(tested == catalogue, "an instructor test for every aeroplane in the roster, and no "
                               "other: " +
                                   std::to_string(tested.size()) + " for " +
                                   std::to_string(catalogue.size()));
    std::printf("  %zu (lesson, aeroplane) pairs: %zu demonstrated, %zu named as left out\n",
                pairs, taught, left_out().size());
    check(pairs == 6 * catalogue.size(),
          "six lessons for every aeroplane: " + std::to_string(pairs) + " pairs");
    check(taught + left_out().size() == pairs,
          "every pair demonstrated or named: " + std::to_string(taught + left_out().size()) +
              " of " + std::to_string(pairs));
}

GLIDESLOPE_TEST(the_737_300_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("737-300");
}

GLIDESLOPE_TEST(the_747_400_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("747-400");
}

GLIDESLOPE_TEST(the_787_8_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("787-8");
}

GLIDESLOPE_TEST(the_a320_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("a320");
}

GLIDESLOPE_TEST(the_a380_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("a380");
}

GLIDESLOPE_TEST(the_b2_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("b2");
}

GLIDESLOPE_TEST(the_c172p_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("c172p");
}

GLIDESLOPE_TEST(the_c182_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("c182");
}

GLIDESLOPE_TEST(the_f15c_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("f15c");
}

GLIDESLOPE_TEST(the_f22_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("f22");
}

GLIDESLOPE_TEST(the_f35b_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("f35b");
}

GLIDESLOPE_TEST(the_j3cub_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("j3cub");
}

GLIDESLOPE_TEST(the_learjet35a_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("learjet35a");
}

GLIDESLOPE_TEST(the_mosquito_fb6_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("mosquito-fb6");
}

GLIDESLOPE_TEST(the_pa28_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("pa28");
}

GLIDESLOPE_TEST(the_short_s23_is_demonstrated_every_lesson_of_her_class_and_handed_over) {
    every_lesson_of_her_class("short_s23");
}

// **A lesson that does not say how it is demonstrated is refused**, saying
// what it lacks, and an `instructor` line naming no exercise is refused
// where it is written.
GLIDESLOPE_TEST(a_lesson_the_instructor_cannot_demonstrate_is_refused_and_says_why) {
    const char* without = "name A lesson\nteaches light-aircraft\nstage One\ndo It\n"
                          "until position/h-agl-ft >= 500\n";
    const Lesson lesson = glideslope::sim::parse_lesson("without", without);
    check(!lesson.demonstration.has_value(), "a lesson need not be demonstrable to be read");
    bool refused = false;
    try {
        const auto entry = glideslope::sim::find_aircraft(data(), "c172p");
        Instructor instructor(data(), entry, lesson, a_runway(),
                              std::make_shared<glideslope::sim::FunctionTerrain>(
                                  [](double, double) { return 0.0; }));
    } catch (const glideslope::sim::LessonError& e) {
        refused = std::string(e.what()).find("instructor EXERCISE") != std::string::npos;
    }
    check(refused, "the instructor refuses a lesson that does not say how it is demonstrated");
    // **A lesson for another class is refused**: a fighter's stall lesson
    // is a fighter's, its bands a jet's, and a Cessna is not judged by them.
    bool wrong_class = false;
    try {
        const auto lessons = glideslope::sim::read_lessons(data());
        const auto fighter = std::find_if(lessons.begin(), lessons.end(), [](const Lesson& l) {
            return l.id == "fighter-stalls";
        });
        check(fighter != lessons.end(), "there is a fighter's stall lesson");
        Instructor instructor(data(), glideslope::sim::find_aircraft(data(), "c172p"), *fighter,
                              a_runway(),
                              std::make_shared<glideslope::sim::FunctionTerrain>(
                                  [](double, double) { return 0.0; }));
    } catch (const glideslope::sim::LessonError& e) {
        wrong_class = std::string(e.what()) ==
                      "c172p is light-aircraft, and fighter-stalls teaches fighter";
        std::printf("  refused: %s\n", e.what());
    }
    check(wrong_class, "the instructor refuses a lesson for another class, saying so");
    bool said_where = false;
    try {
        (void)glideslope::sim::parse_lesson(
            "wrong", "name A lesson\nteaches light-aircraft\ninstructor aerobatics\n");
    } catch (const glideslope::sim::LessonError& e) {
        said_where = std::string(e.what()).find("line 3") != std::string::npos;
    }
    check(said_where, "an instructor line naming no exercise is refused at its line");
}

namespace {

// **One lesson demonstrated in the Cessna, and then flown by a scripted
// player's hands** (frontend::LessonTestPilot, as the window client's
// `--test-lesson-pilot` flies them) until her own attempt is over, or
// twenty-five minutes of simulated time.
struct Hers {
    bool over = false;
    std::size_t completed = 0;
    std::vector<std::string> demonstration;
    std::vector<std::string> debrief;
};

Hers fly_it_herself(const std::string& id, glideslope::frontend::LessonTestHand hand) {
    const auto lessons = glideslope::sim::read_lessons(data());
    const auto lesson = std::find_if(lessons.begin(), lessons.end(),
                                     [&](const Lesson& l) { return l.id == id; });
    check(lesson != lessons.end(), "there is a lesson " + id);
    Instructor instructor(data(), glideslope::sim::find_aircraft(data(), "c172p"), *lesson,
                          a_runway(),
                          std::make_shared<glideslope::sim::FunctionTerrain>(
                              [](double, double) { return 0.0; }));
    glideslope::frontend::LessonTestPilot pilot(hand);
    Hers out;
    for (std::int64_t tick = 0; tick < 1500 * steps_per_second; ++tick) {
        if (instructor.part() == Instructor::Part::handed_over) {
            if (instructor.attempt_over()) {
                break;
            }
            instructor.controller().set_pilot(pilot.fly(instructor.aircraft().state(),
                                                         glideslope::test::controls_as_started(instructor.aircraft()),
                                                         1.0 / steps_per_second));
        }
        (void)instructor.step();
    }
    out.over = instructor.attempt_over();
    out.completed = instructor.attempt_flown();
    out.demonstration = instructor.run().debrief_lines();
    out.debrief = instructor.attempt().debrief_lines();
    return out;
}

bool names(const std::vector<std::string>& lines, const std::string& fault) {
    return std::find(lines.begin(), lines.end(), fault) != lines.end();
}

} // namespace

// **After the hand-over she flies the lesson herself, and is judged on her
// own flying**, apart from the demonstration's: the turns lesson in the
// Cessna flown well (30 degrees of bank) to every stage and nothing to do
// differently, and badly (60 degrees) to every stage and "Hold the bank
// steady through the turn", which the demonstration did not say; and a
// take-off lesson put back on the threshold, stopped, for her to fly from
// the start, and stopped part-way (as handing her to the AI stops it) with
// the stages she flew counted.
GLIDESLOPE_TEST(after_the_hand_over_she_flies_the_lesson_herself_and_is_debriefed_on_her_own_flying) {
    using glideslope::frontend::LessonTestHand;
    const std::string bank_fault = "Hold the bank steady through the turn";
    const Hers well = fly_it_herself("light-aircraft-turns", LessonTestHand::well);
    std::printf("  well: %zu of 3, %zu to do differently\n", well.completed, well.debrief.size());
    for (const auto& line : well.debrief) {
        std::printf("    %s\n", line.c_str());
    }
    check(well.over && well.completed == 3 && well.debrief.empty(),
          "flown well, all three stages and nothing to do differently");
    const Hers badly = fly_it_herself("light-aircraft-turns", LessonTestHand::badly);
    std::printf("  badly: %zu of 3, %zu to do differently\n", badly.completed,
                badly.debrief.size());
    for (const auto& line : badly.debrief) {
        std::printf("    %s\n", line.c_str());
    }
    check(badly.over && badly.completed == 3 && names(badly.debrief, bank_fault),
          "flown badly, all three stages and the bank named");
    check(!names(badly.demonstration, bank_fault),
          "and the demonstration's debrief does not name it: the debrief is hers");

    // **A take-off begins on the threshold again**, stopped, for her.
    const auto lessons = glideslope::sim::read_lessons(data());
    const auto take_off = std::find_if(lessons.begin(), lessons.end(), [](const Lesson& l) {
        return l.id == "light-aircraft-take-off";
    });
    check(take_off != lessons.end(), "there is a light aeroplane's take-off lesson");
    Instructor instructor(data(), glideslope::sim::find_aircraft(data(), "c172p"), *take_off,
                          a_runway(),
                          std::make_shared<glideslope::sim::FunctionTerrain>(
                              [](double, double) { return 0.0; }));
    instructor.put_back_for_her_turn(true);
    std::int64_t tick = 0;
    while (instructor.part() != Instructor::Part::handed_over && tick < 600 * steps_per_second) {
        (void)instructor.step();
        ++tick;
    }
    const auto at = instructor.aircraft().state();
    const double off_m = std::hypot((at.latitude_deg - a_runway().threshold_lat_deg) * 111000.0,
                                    (at.longitude_deg - a_runway().threshold_lon_deg) * 92000.0);
    std::printf("  take-off handed over %.1f m from the threshold, %.1f ft up, %.1f kt\n", off_m,
                at.height_above_ground_ft, at.airspeed_kts);
    check(instructor.part() == Instructor::Part::handed_over && instructor.run().finished(),
          "the take-off was demonstrated and handed over");
    check(off_m < 30.0 && at.height_above_ground_ft < 10.0 && at.airspeed_kts < 5.0,
          "handed over on the threshold, stopped, to fly the take-off from the start");
    check(instructor.attempt().stage() == 0 && !instructor.attempt_over(),
          "her own attempt begins at its first stage");
    // Full throttle and nothing else for twenty seconds, then her flight
    // over part-way, as a wreck ends it: judged as it stood, and counted as
    // the stages she had flown, not the lesson's end the judging takes it to.
    glideslope::sim::Controls hands = glideslope::test::controls_as_started(instructor.aircraft());
    hands.throttle = 1.0;
    for (int i = 0; i < 20 * steps_per_second; ++i) {
        instructor.controller().set_pilot(hands);
        (void)instructor.step();
    }
    const std::size_t flown = instructor.attempt().completed();
    instructor.stop_the_attempt(true);
    std::printf("  take-off stopped after %zu of %zu stages\n", flown, take_off->stages.size());
    check(instructor.attempt_over() && instructor.attempt_flown() == flown &&
              instructor.attempt_wrecked() && flown < take_off->stages.size(),
          "ended part-way, her attempt is over with the stages she flew");

    // **Put back with the levers the lesson begins with**: a retractable
    // gear, up in the demonstration's climb, is down on the runway she is
    // put back on and stays down, her own hands asking it down.
    const auto business = std::find_if(lessons.begin(), lessons.end(), [](const Lesson& l) {
        return l.id == "business-jet-take-off";
    });
    check(business != lessons.end(), "there is a business jet's take-off lesson");
    Instructor jet(data(), glideslope::sim::find_aircraft(data(), "learjet35a"), *business,
                   a_runway(),
                   std::make_shared<glideslope::sim::FunctionTerrain>(
                       [](double, double) { return 0.0; }));
    jet.put_back_for_her_turn(true);
    tick = 0;
    double gear_at_end = -1.0;
    while (jet.part() != Instructor::Part::handed_over && tick < 600 * steps_per_second) {
        // Read before the step, so the last is the demonstration's end,
        // not the hand-over's step, which puts her back.
        gear_at_end = jet.aircraft().property("gear/gear-pos-norm");
        (void)jet.step();
        ++tick;
    }
    double least_gear = 1.0;
    glideslope::sim::Controls jet_hands;
    jet_hands.gear = 1.0;
    for (int i = 0; i < 3 * steps_per_second; ++i) {
        jet.controller().set_pilot(jet_hands);
        (void)jet.step();
        least_gear = std::min(least_gear, jet.aircraft().property("gear/gear-pos-norm"));
    }
    std::printf("  business jet: gear %.2f at the demonstration's end, at least %.2f in her "
                "first 3 s on the threshold, %.1f ft up\n",
                gear_at_end, least_gear, jet.aircraft().state().height_above_ground_ft);
    check(gear_at_end < 0.5, "the demonstration ended with her gear up");
    check(least_gear > 0.99, "put back on the threshold, her gear stays down");

    // **An approach is put back two miles out, on the path, with its flap**,
    // and a circuit on the threshold, stopped, as each lesson begins - each
    // in the Cessna, at its hand-over's step.
    const auto put_back = [&](const std::string& id) {
        const auto found = std::find_if(lessons.begin(), lessons.end(),
                                        [&](const Lesson& l) { return l.id == id; });
        check(found != lessons.end(), "there is a lesson " + id);
        auto in = std::make_unique<Instructor>(
            data(), glideslope::sim::find_aircraft(data(), "c172p"), *found, a_runway(),
            std::make_shared<glideslope::sim::FunctionTerrain>(
                [](double, double) { return 0.0; }));
        in->put_back_for_her_turn(true);
        std::int64_t t = 0;
        while (in->part() != Instructor::Part::handed_over && t < 1500 * steps_per_second) {
            (void)in->step();
            ++t;
        }
        check(in->part() == Instructor::Part::handed_over, id + " was handed over");
        return in;
    };
    const auto from_threshold_m = [](const glideslope::sim::AircraftState& s) {
        return std::hypot((s.latitude_deg - a_runway().threshold_lat_deg) * 111000.0,
                          (s.longitude_deg - a_runway().threshold_lon_deg) * 92000.0);
    };
    {
        const auto approach = put_back("light-aircraft-approach-and-landing");
        const auto s = approach->aircraft().state();
        const double flap = approach->aircraft().property("fcs/flap-pos-norm");
        const double wanted =
            glideslope::sim::approach_speeds(data(), "c172p").flap;
        std::printf("  approach handed over %.0f m from the threshold, %.0f ft up, %.1f kt, "
                    "flap %.2f of %.2f\n",
                    from_threshold_m(s), s.height_above_ground_ft, s.airspeed_kts, flap, wanted);
        check(std::abs(from_threshold_m(s) - 2.0 * 1852.0) < 150.0 &&
                  s.height_above_ground_ft > 500.0 && s.height_above_ground_ft < 800.0,
              "the approach is put back two miles out on the glidepath");
        check(std::abs(flap - wanted) < 0.05, "with her landing flap set");
        check(approach->attempt().stage() == 0, "her approach begins at its first stage");
    }
    {
        const auto circuit = put_back("light-aircraft-circuit");
        const auto s = circuit->aircraft().state();
        std::printf("  circuit handed over %.1f m from the threshold, %.1f ft up, %.1f kt\n",
                    from_threshold_m(s), s.height_above_ground_ft, s.airspeed_kts);
        check(from_threshold_m(s) < 30.0 && s.height_above_ground_ft < 10.0 &&
                  s.airspeed_kts < 5.0,
              "the circuit is put back on the threshold, stopped");
        check(circuit->attempt().stage() == 0, "her circuit begins at its first stage");
    }
}

namespace {

// **Water off a coast, with a hill on it**: the sea everywhere at its own
// height, 0 m, but for a block of land `high_m` tall, `from_m` to `to_m`
// along `bearing_deg` from (-33.844, 151.290) and `half_m` either side of
// that line - the water under the flying boat, as off Sydney's South Head,
// where the lane she was taught on had its approach over the cliffs behind
// her (CI run 50228558476).
constexpr double coast_lat_deg = -33.844;
constexpr double coast_lon_deg = 151.290;

std::shared_ptr<glideslope::sim::FunctionTerrain> sea_with_a_hill(double bearing_deg, double from_m,
                                                                  double to_m, double half_m,
                                                                  double high_m) {
    const auto hill = [=](double lat, double lon) {
        const double north =
            (lat - coast_lat_deg) * glideslope::sim::metres_per_degree_latitude(coast_lat_deg);
        const double east =
            (lon - coast_lon_deg) * glideslope::sim::metres_per_degree_longitude(coast_lat_deg);
        const double rad = bearing_deg * 3.14159265358979323846 / 180.0;
        const double along = north * std::cos(rad) + east * std::sin(rad);
        const double across = -north * std::sin(rad) + east * std::cos(rad);
        return along >= from_m && along <= to_m && std::abs(across) <= half_m;
    };
    return std::make_shared<glideslope::sim::FunctionTerrain>(
        [=](double lat, double lon) { return hill(lat, lon) ? high_m : 0.0; },
        [=](double lat, double lon) { return !hill(lat, lon); });
}

// **A corridor of water along one way, on land with a hill on it**: land
// everywhere at the sea's height, 0 m, but for water 30 m either side of the
// line from 50 m behind (-33.844, 151.290) to 50 m past a lane's length
// along `heading_deg` - so that no other way's lane is all water, and the
// rule alone decides whether that way's is taken - and a block of land
// `high_m` tall from `from_m` to `to_m` along `bearing_deg`, 150 m either
// side of that line.
std::shared_ptr<glideslope::sim::FunctionTerrain> corridor_with_a_hill(double heading_deg,
                                                                      double bearing_deg,
                                                                      double from_m, double to_m,
                                                                      double high_m) {
    const auto along_across = [](double lat, double lon, double towards_deg, double& along,
                                 double& across) {
        const double north =
            (lat - coast_lat_deg) * glideslope::sim::metres_per_degree_latitude(coast_lat_deg);
        const double east =
            (lon - coast_lon_deg) * glideslope::sim::metres_per_degree_longitude(coast_lat_deg);
        const double rad = towards_deg * 3.14159265358979323846 / 180.0;
        along = north * std::cos(rad) + east * std::sin(rad);
        across = -north * std::sin(rad) + east * std::cos(rad);
    };
    const double lane_m = glideslope::sim::water_lane_m;
    const auto wet = [=](double lat, double lon) {
        double along = 0.0;
        double across = 0.0;
        along_across(lat, lon, heading_deg, along, across);
        return along >= -50.0 && along <= lane_m + 50.0 && std::abs(across) <= 30.0;
    };
    const auto hill = [=](double lat, double lon) {
        double along = 0.0;
        double across = 0.0;
        along_across(lat, lon, bearing_deg, along, across);
        return along >= from_m && along <= to_m && std::abs(across) <= 150.0;
    };
    return std::make_shared<glideslope::sim::FunctionTerrain>(
        [=](double lat, double lon) { return hill(lat, lon) && !wet(lat, lon) ? high_m : 0.0; },
        wet);
}

} // namespace

// **A flying boat is never taught on water whose approach or departure is
// over land above 20:1** (sim::water_lane). For every way a lane can point,
// the water a corridor along that way alone: the lane is taken with no hill;
// taken with a hill 20 m tall, under the surface, on its approach (600 to
// 2,000 m behind her) and then on its departure (600 to 1,600 m past the
// lane's end); and refused, saying why, with a hill 100 m tall at each.
// Every case is one the rule decides - no other lane is water - and the
// count of each is asserted: 36 taken bare, 72 taken under the surface, 72
// refused.
GLIDESLOPE_TEST(a_flying_boat_is_never_taught_on_water_whose_approach_or_departure_rises_above_twenty_to_one) {
    const double end_m = glideslope::sim::water_lane_m;
    std::size_t bare = 0;
    std::size_t under = 0;
    std::size_t refused = 0;
    std::vector<std::string> wrong; // each case the rule decided wrongly, by name
    for (int heading = 0; heading < 360; heading += 10) {
        const double h = static_cast<double>(heading);
        const std::string way = std::to_string(heading);
        std::string why;
        {
            auto plain = corridor_with_a_hill(h, h, 1.0, 0.0, 0.0); // no hill
            const auto lane = glideslope::sim::water_lane(*plain, coast_lat_deg, coast_lon_deg, why);
            if (!(lane && lane->heading_deg == h)) {
                wrong.push_back("bare " + way);
            }
            bare += lane && lane->heading_deg == h ? 1U : 0U;
        }
        for (const bool approach : {true, false}) {
            const double bearing = approach ? h + 180.0 : h;
            const double from = approach ? 600.0 : end_m + 600.0;
            const double to = approach ? 2000.0 : end_m + 1600.0;
            const std::string end = approach ? "approach" : "departure";
            // 20 m is under the surface from 400 m out.
            auto low = corridor_with_a_hill(h, bearing, from, to, 20.0);
            const auto kept = glideslope::sim::water_lane(*low, coast_lat_deg, coast_lon_deg, why);
            if (!(kept && kept->heading_deg == h)) {
                wrong.push_back("under " + end + " " + way);
            }
            under += kept && kept->heading_deg == h ? 1U : 0U;
            auto high = corridor_with_a_hill(h, bearing, from, to, 100.0);
            why.clear();
            const auto gone = glideslope::sim::water_lane(*high, coast_lat_deg, coast_lon_deg, why);
            if (gone || why.find("clear of the ground") == std::string::npos) {
                wrong.push_back("above " + end + " " + way);
            }
            refused += !gone ? 1U : 0U;
        }
    }
    std::printf("  %zu of 36 taken bare, %zu of 72 under the surface, %zu of 72 refused\n", bare,
                under, refused);
    std::string named;
    for (const std::string& w : wrong) {
        named += " " + w;
    }
    check(wrong.empty(), "every case decided as the rule says; wrong:" + named);
    check(bare == 36 && under == 72 && refused == 72,
          "every way a lane can point, and both its ends, decided by the rule");
}

// **Every place on a lake is asked, and only the lake's** (sim::lake_places):
// open sea to 3 km from her is 29 places a kilometre apart, each with a lane;
// a round lake 2,800 m across on flat ground is 5, each refused for want of
// water; one of 8 km walled by ground 500 m tall is 49, each refused for the
// ground past its ends, and a second lake 12 km off is none of them; and a
// place on land is no lake at all.
GLIDESLOPE_TEST(every_place_on_a_lake_is_asked_for_a_lane_and_refused_for_its_own_reason) {
    const double north = glideslope::sim::metres_per_degree_latitude(coast_lat_deg);
    const double east = glideslope::sim::metres_per_degree_longitude(coast_lat_deg);
    const auto round_lake = [&](double radius_m, double wall_m) {
        const auto wet = [=](double lat, double lon) {
            const double n = (lat - coast_lat_deg) * north;
            const double e = (lon - coast_lon_deg) * east;
            return std::hypot(n, e) <= radius_m || std::hypot(n - 12000.0, e) <= radius_m;
        };
        return std::make_shared<glideslope::sim::FunctionTerrain>(
            [=](double lat, double lon) { return wet(lat, lon) ? 0.0 : wall_m; }, wet);
    };
    struct Case {
        const char* what;
        double radius_m;
        double wall_m;
        double within_m;
        std::size_t places, taught, too_short;
    };
    const std::vector<Case> cases = {{"open sea, to 3 km", 1.0e6, 0.0, 3001.0, 29, 29, 0},
                                     {"2,800 m across, flat shores", 1400.0, 0.0, 15000.0, 5, 0, 5},
                                     {"8 km across, walled", 4001.0, 500.0, 15000.0, 49, 0, 0}};
    std::size_t right = 0;
    for (const Case& c : cases) {
        const auto lake = round_lake(c.radius_m, c.wall_m);
        const auto places = glideslope::sim::lake_places(*lake, coast_lat_deg, coast_lon_deg,
                                                         1000.0, c.within_m);
        std::size_t taught = 0;
        std::size_t too_short = 0;
        for (const auto& p : places) {
            taught += p.lane ? 1U : 0U;
            too_short += p.too_short ? 1U : 0U;
        }
        const bool ok = places.size() == c.places && taught == c.taught && too_short == c.too_short;
        std::printf("  %-28s %zu places, %zu taught, %zu too short, %zu not clear%s\n", c.what,
                    places.size(), taught, too_short, places.size() - taught - too_short,
                    ok ? "" : "  <- WRONG");
        right += ok ? 1U : 0U;
    }
    const auto lake = round_lake(1400.0, 0.0);
    const bool none_on_land =
        glideslope::sim::lake_places(*lake, coast_lat_deg + 5000.0 / north, coast_lon_deg).empty();
    check(right == cases.size() && none_on_land, "every place of every lake counted by its reason");
}

// **The S.23's circuit demonstrated from water with high ground behind it**,
// as CI's run 50228558476 had her off South Head, is flown to the hand-over
// and not wrecked: a hill 100 m tall from 600 to 2,000 m behind the first
// lane, the one her approach flew into before the lane looked past its own
// water.
GLIDESLOPE_TEST(the_s23_circuit_from_water_with_high_ground_behind_its_first_lane_is_not_wrecked) {
    const auto lessons = glideslope::sim::read_lessons(data());
    const auto lesson = std::find_if(lessons.begin(), lessons.end(),
                                     [](const Lesson& l) { return l.id == "seaplane-circuit"; });
    check(lesson != lessons.end(), "the seaplane circuit is a lesson");
    const auto entry = glideslope::sim::find_aircraft(data(), "short_s23");
    auto terrain = sea_with_a_hill(180.0, 600.0, 2000.0, 300.0, 100.0);
    std::string why;
    const auto lane = glideslope::sim::water_lane(*terrain, coast_lat_deg, coast_lon_deg, why);
    check(lane.has_value(), "a lane is found: " + why);
    std::printf("  taught on %s\n", lane ? lane->name.c_str() : "nothing");
    Instructor instructor(data(), entry, *lesson, *lane, terrain);
    glideslope::sim::GroundJudge judge(true);
    std::optional<std::string> wrecked;
    for (std::int64_t tick = 0; tick < 900 * steps_per_second && !wrecked &&
                                instructor.part() != Instructor::Part::handed_over;
         ++tick) {
        (void)instructor.step();
        wrecked = judge.judge(instructor.aircraft());
    }
    std::printf("  %s, %zu of %zu stages flown\n", wrecked ? wrecked->c_str() : "not wrecked",
                instructor.run().completed(), lesson->stages.size());
    check(!wrecked, "she is not wrecked");
    check(instructor.part() == Instructor::Part::handed_over &&
              instructor.run().completed() == lesson->stages.size(),
          "and is handed over with every stage flown");
}

// **A flying boat given to an owner's instructor settles afloat in the
// owner's steps** - the server's, which owns her - and not in the lesson's
// making: none of her steps is flown as the lesson begins; 3,600 steps at
// idle are flown through `fly` and `stepped`, the lesson settling; and the
// demonstration's first step leaves her where the other constructor's
// settling, flown inside it, and that first step leave her, to the bit. At
// the put-back for her own turn the same: 3,600 more at idle between the
// demonstration's end and the hand-over.
GLIDESLOPE_TEST(a_flying_boat_given_to_an_owners_instructor_settles_afloat_in_its_steps) {
    const auto lessons = glideslope::sim::read_lessons(data());
    const auto lesson = std::find_if(lessons.begin(), lessons.end(),
                                     [](const Lesson& l) { return l.id == "seaplane-take-off"; });
    check(lesson != lessons.end(), "the seaplane take-off is a lesson");
    const auto entry = glideslope::sim::find_aircraft(data(), "short_s23");
    auto sea = std::make_shared<glideslope::sim::FunctionTerrain>(
        [](double, double) { return 0.0; }, [](double, double) { return true; });
    std::string why;
    const auto lane = glideslope::sim::water_lane(*sea, coast_lat_deg, coast_lon_deg, why);
    check(lane.has_value(), "a lane is found: " + why);

    glideslope::sim::Aircraft aircraft(data() / "jsbsim", entry.model);
    aircraft.set_terrain(sea);
    std::unique_ptr<glideslope::sim::Controller> controller;
    Instructor owners(data(), entry, *lesson, *lane, aircraft, controller);
    owners.put_back_for_her_turn(true);
    check(owners.part() == Instructor::Part::settling, "the lesson begins settling");
    check(owners.afloat_steps_left() == 30 * steps_per_second,
          "with 3,600 steps afloat to fly, none flown in its making");
    check(aircraft.state().sim_time_s == 0.0, "her clock where her start put it");
    check(controller != nullptr, "and the owner's slot has a controller meanwhile");
    // **The AI's**, as the owner tells her clients: a server says who flies
    // her by it, and one that said her person did had her window client
    // predict her through the settling, and stall (CI run 50398512862).
    check(controller != nullptr &&
              controller->flying() == glideslope::sim::Controller::Flying::ai,
          "and it is the AI's while she settles, not her person's");
    const auto owner_step = [&] {
        const glideslope::sim::Controls flown = owners.fly();
        aircraft.set_controls(flown);
        aircraft.step();
        owners.stepped();
        return flown;
    };
    std::int64_t idle = 0;
    bool all_idle = true;
    while (owners.part() == Instructor::Part::settling && idle < 60 * steps_per_second) {
        const glideslope::sim::Controls flown = owner_step();
        if (owners.part() != Instructor::Part::settling) {
            break;
        }
        all_idle = all_idle && flown.throttle == 0.0;
        ++idle;
    }
    std::printf("  %lld steps settling afloat\n", static_cast<long long>(idle));
    check(idle == 30 * steps_per_second && all_idle, "3,600 steps settled at idle");

    // The other constructor settles her inside itself; its first step is
    // the demonstration's, as the owner's last was.
    Instructor own(data(), entry, *lesson, *lane, sea);
    (void)own.step();
    const glideslope::sim::AircraftState theirs = own.aircraft().state();
    const glideslope::sim::AircraftState mine = aircraft.state();
    std::printf("  settled: %.9f %.9f %.4f ft at %.4f s; the other's %.9f %.9f %.4f ft at %.4f s\n",
                mine.latitude_deg, mine.longitude_deg, mine.altitude_ft, mine.sim_time_s,
                theirs.latitude_deg, theirs.longitude_deg, theirs.altitude_ft,
                theirs.sim_time_s);
    check(mine.latitude_deg == theirs.latitude_deg &&
              mine.longitude_deg == theirs.longitude_deg &&
              mine.altitude_ft == theirs.altitude_ft && mine.sim_time_s == theirs.sim_time_s,
          "where the other constructor's settling leaves her, to the bit");

    std::int64_t steps = 0;
    while (!owners.run().finished() && steps < 600 * steps_per_second) {
        (void)owner_step();
        ++steps;
    }
    check(owners.run().finished(), "the demonstration is flown");
    std::int64_t put_back = 0;
    while (owners.part() != Instructor::Part::handed_over && put_back < 60 * steps_per_second) {
        (void)owner_step();
        ++put_back;
    }
    std::printf("  demonstrated in %lld steps; %lld from its end to the hand-over\n",
                static_cast<long long>(steps), static_cast<long long>(put_back));
    // The step that puts her back is the first of the 3,600 at idle; the
    // one after the last hands her over.
    check(owners.part() == Instructor::Part::handed_over && put_back == 30 * steps_per_second + 1,
          "settled afloat again, 3,600 steps, before she is handed over for her turn");
}
