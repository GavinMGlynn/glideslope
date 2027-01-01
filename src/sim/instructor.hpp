#pragma once

// **The instructor**: the AI pilot flying a lesson first, as a demonstration,
// and then handing the aeroplane to its pilot - a controller swap and nothing
// more (REQUIREMENTS.md 4.3 and section 5).
//
// A lesson says how it is demonstrated (`instructor` in its file, src/sim/
// lesson.hpp); this is what each of those is. They are the six the tests'
// demonstrations flew - a take-off from the runway, an approach from two miles
// out on the glidepath, a whole circuit from the runway, and in the air a
// climb and descent, a stall and its recovery, and a turn - and they fly the
// same autopilots the AI pilot flies everything with: the take-off's, the
// approach's, the go-around's circuit, and the plain one asked for a height,
// a heading or a speed.
//
// **Where a lesson begins is the instructor's too**, since it is where the
// demonstration starts: on the runway's threshold, two miles out on its
// approach, or in the air over it at the height the lesson is practised at
// (3,000 ft where it names none). The aeroplane is loaded as the figures its
// lesson names were measured at, because a reference speed belongs to a
// weight.
//
// **The demonstration is judged as it is flown** by the lesson's own
// `LessonRun`, and once that is over the controls are handed to the pilot
// on the next step. The pilot's controls are the caller's to set
// (`controller().set_pilot`) from then on - a person's hands, or a test's -
// and **her own flying of the lesson is judged by it too** (`attempt`),
// apart from the demonstration's.
//
// This is the simulation's: it reads and flies an aircraft, and draws
// nothing.

#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/circuit.hpp"
#include "sim/controller.hpp"
#include "sim/departure.hpp"
#include "sim/lander.hpp"
#include "sim/lesson.hpp"
#include "sim/lesson_run.hpp"
#include "sim/terrain.hpp"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace glideslope::sim {

// **The water a flying boat is taught on**, from where she is (the server's
// lesson for her): a lane of `water_lane_m` beginning under her, pointing
// the first way from north round to the right, by ten degrees, along which
// it is all water - looked at every 100 m - and **whose approach and
// departure are clear**: no land past either end of it above a surface
// rising at 20:1 from the water at the lane's ends, out to eight miles, on
// the lane's line and 100 m either side of it.
// Her elevation is the water's under her, above the ellipsoid.
//
// The lane alone was looked at once, and a lane off Sydney's South Head
// was all water for 3,000 m ahead with its approach over the cliffs behind
// her: the circuit's final flew a three-degree glidepath into the ground
// 1,237 m short of her (CI run 50228558476). **20:1 is the approach
// surface of a visual runway** (14 CFR 77.19(d)) and the steepest approach
// a seaplane base's guidance calls safe (ACRP Report 78, citing FAA AC
// 150/5395-1A); the seaplane handbook would have the approach over the
// water, but a lane needs only the ground below the path, not water.
//
// None, and why, where she is not over water or no way is.
inline constexpr double water_lane_m = 3000.0;
std::optional<Runway> water_lane(Terrain& terrain, double latitude_deg, double longitude_deg,
                                 std::string& why);

// **Every place on a lake, and whether she could be taught from it**: the
// places on a grid `spacing_m` apart, north and east of a place on its water,
// that are water, joined to it through others that are, and no farther than
// `within_m` from it - each with the lane `water_lane` finds there, or why
// it is refused. None where the place given is not water.
struct LakePlace {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    std::optional<Runway> lane;
    bool too_short = false; // refused: no way is water_lane_m of water
};
std::vector<LakePlace> lake_places(Terrain& terrain, double latitude_deg, double longitude_deg,
                                   double spacing_m = 1000.0, double within_m = 15000.0);

// **This aeroplane's own figures, for a lesson**, resolved without throwing:
// what she does not publish reads nought (and `cannot_be_taught` says so).
// Her take-off speeds are her book's alone - an aeroplane whose take-off
// speeds are measured from her model, for a plan, has none here.
LessonSpeeds lesson_speeds(const std::filesystem::path& data, const std::string& model);

// The take-off speeds her book gives (sim::departure_speeds); throws for an
// aeroplane whose are measured from her model, as a lesson teaches the book.
DepartureSpeeds book_departure_speeds(const std::filesystem::path& data,
                                      const std::string& model);

// **Loaded as her figures were measured**: at her climbing speed's loading,
// or with none, her approach speed's. Each of these three returns the name
// of the loading she was loaded at, as her figures file names it - what a
// client predicting her is told (`AIRCRAFT`) - or empty where none was.
std::string load_as_its_figures_were_measured(Aircraft& aircraft,
                                              const std::filesystem::path& data,
                                              const std::string& model);
// At the loading her lift-off speed was measured at.
std::string load_for_the_take_off(Aircraft& aircraft, const std::filesystem::path& data,
                                  const std::string& model);
// At the loading her approach speed belongs to.
std::string load_for_the_approach(Aircraft& aircraft, const std::filesystem::path& data,
                                  const std::string& model);
// A rate of climb she has, for a demonstration to ask for: seven tenths of
// her published rate, and never more than `most_fpm`; `most_fpm` where she
// publishes none.
double a_climb_it_can_manage(const std::filesystem::path& data, const std::string& model,
                             double most_fpm = 600.0);

// **Every figure a lesson's beginning reads**, for `entry` and how
// `lesson` is demonstrated: its speeds, and what the demonstration flies by
// - read ahead, on a thread of its own, by an owner whose step is not to
// read them (a server's: 9 ms of a debug build's 8.3 ms step). A figure
// that threw is kept, and thrown where the lesson begins, as reading it
// there would have.
struct LessonFigures {
    LessonSpeeds speeds;
    std::optional<DepartureSpeeds> departure; // begun from the runway
    std::optional<ApproachSpeeds> approach;   // a circuit, an approach, the stalls
    std::optional<double> joined_climb_fpm;   // a circuit
    std::optional<double> climb_fpm;          // in the air
    std::exception_ptr failed;
};
LessonFigures read_lesson_figures(const std::filesystem::path& data, const CatalogueEntry& entry,
                                  const Lesson& lesson);

class Instructor {
public:
    enum class Part {
        settling,      // in the air, the autopilot settling her before the lesson
        demonstrating, // the instructor flying the lesson, judged as it goes
        handed_over,   // the pilot's, flying the lesson herself, judged as she goes
    };

    // **The lesson begun**: `entry`'s aeroplane built from `data`, over
    // `terrain`, put where `lesson` begins at `runway`, and given to the AI.
    // Throws LessonError for a lesson that does not say how it is
    // demonstrated, for an aeroplane not of the class it teaches, or for one
    // it cannot be taught to (`cannot_be_taught`).
    Instructor(const std::filesystem::path& data, const CatalogueEntry& entry, Lesson lesson,
               const Runway& runway, std::shared_ptr<Terrain> terrain);
    // **The lesson begun on an aircraft someone else owns** - the server's,
    // which owns every aircraft: `aircraft` is put where the lesson begins
    // and loaded for it, over the terrain it already has, and the AI's
    // controller for it is made into `controller`, the owner's, which keeps
    // it. Both must outlive the instructor, and `controller` must not be
    // replaced by the owner while it lives (the instructor makes it afresh
    // when it puts her back for her own turn, `put_back_for_her_turn`); the owner flies each step through `fly` and
    // `stepped` rather than `step`. Throws as the other does - and for any
    // of her figures it cannot read - before either is touched: every
    // figure she is flown by is read before she is loaded, moved or given
    // a controller. (JSBSim refusing the start, as `Aircraft::initialize`
    // can, would leave her loaded and moved.)
    //
    // **A flying boat settles afloat in the owner's steps**, not here: the
    // half minute on her hull at idle (as the other's settles her before
    // it returns) is flown through `fly` and `stepped`, the lesson
    // `settling` meanwhile, and the same again at the put-back for her own
    // turn before she is handed over - so that beginning a lesson, or her
    // turn, costs the owner's step no 3,600 steps of hers (a server's step
    // loop stood 1.6 s in a debug build).
    Instructor(const std::filesystem::path& data, const CatalogueEntry& entry, Lesson lesson,
               const Runway& runway, Aircraft& aircraft, std::unique_ptr<Controller>& controller);
    // The same, with its figures read ahead (`read_lesson_figures`, for the
    // same `entry` and `lesson`).
    Instructor(const std::filesystem::path& data, const CatalogueEntry& entry, Lesson lesson,
               const Runway& runway, Aircraft& aircraft, std::unique_ptr<Controller>& controller,
               const LessonFigures& figures);
    ~Instructor();
    Instructor(const Instructor&) = delete;
    Instructor& operator=(const Instructor&) = delete;

    // One step: the instructor says what to fly, the controller flies it, the
    // aircraft steps, and the lesson judges it. Once the lesson is over, the
    // controls are handed to the pilot. Returns the controls flown.
    Controls step();
    // **The same step, its halves apart**, for an owner that steps the
    // aircraft itself: `fly` before the aircraft steps - the hand-over, what
    // the instructor asks for, and the controls the controller flies, which
    // the owner sets on the aircraft - and `stepped` after it, which judges
    // the lesson. `step` is `fly`, set, step, `stepped`.
    Controls fly();
    void stepped();

    Part part() const { return part_; }
    // **Settling afloat in the owner's steps** (the owner's constructor):
    // the steps of it still to fly, or 0.
    std::int64_t afloat_steps_left() const {
        return afloat_ == Afloat::none ? 0 : afloat_until_ - tick_;
    }
    // The step the controls were handed over at, or -1.
    std::int64_t handed_over_at() const { return handed_over_at_; }
    std::int64_t steps() const { return tick_; }

    const LessonRun& run() const { return run_; }
    const Lesson& lesson() const { return run_.lesson(); }
    Aircraft& aircraft() { return *aircraft_; }
    const Aircraft& aircraft() const { return *aircraft_; }
    Controller& controller() { return *controller_; }
    // **The loading the lesson flies her at**, by its name in her figures
    // file - set as she is put where the lesson begins, and again where she
    // is put back for her own turn - or empty where it loaded her at none
    // (no figures file), and she is as she was.
    const std::string& loading() const { return loading_; }
    // **How many times it has loaded her**: once as the lesson begins, and
    // again where she is put back for her own turn - each time her tanks
    // filled to the loading again, whatever its name.
    std::uint32_t loads() const { return loads_; }
    // **Each tank's contents as it last loaded her**, pounds, by JSBSim's
    // index - before a flying boat settles on the water, which burns some.
    const std::vector<double>& tanks_at_load_lbs() const { return tanks_at_load_lbs_; }

    // The stage being flown, or nothing once the lesson is over.
    const LessonStage* stage() const;

    // **Her own flying of the lesson, after the hand-over**: the same
    // lesson's stages judged against what her hands do, from where the
    // lesson begins - a lesson begun on the runway or on the approach puts
    // her back there at the hand-over, while the instructor still has her;
    // one in the air is flown on from where the demonstration left her.
    // Its debrief is hers, kept apart from the demonstration's (`run`).
    // (Put back only where `put_back_for_her_turn` asks it.)
    const LessonRun& attempt() const { return attempt_; }
    // Her attempt over: every stage flown, or stopped (`stop_the_attempt`).
    bool attempt_over() const;
    // How many stages she flew: those she had finished when it stopped, not
    // the end a wreck's judging takes the lesson to.
    std::size_t attempt_flown() const {
        return attempt_stopped_ ? attempt_flown_ : attempt_.completed();
    }
    // Whether her flight ended part-way (`stop_the_attempt(true)`).
    bool attempt_wrecked() const { return attempt_wrecked_; }
    // **Put back where the lesson begins at the hand-over**, for her own
    // attempt - the server's lessons, which she flies herself. Off, she is
    // handed over where the demonstration ended, as the command line and
    // the demonstration tests fly it unless they ask it (the take-off,
    // approach and circuit tests do, for every aeroplane). (Put back with
    // the AI's gear-up lever and no squat switch, the Learjet's gear went
    // up on the runway, she sat on her nose, and her wheels let down into
    // the ground diverged her to NaN, which JSBSim's ground-effect table
    // then asserted on - its docs/status/ file of 2026-11-29.)
    void put_back_for_her_turn(bool on) { put_back_ = on; }
    // **Putting her back can fail** as any start can - JSBSim refusing the
    // initial conditions, or a trim that does not converge in the air
    // there is - and then `fly` throws, before she is handed over. For a
    // test: the put-back throws so, as a failed trim would.
    void fail_the_put_back_for_a_test() { fail_put_back_ = true; }

    // **She stopped flying it** - handed to the AI, another lesson asked
    // for, gone - or, `flight_over`, her flight ended part-way (wrecked),
    // when what the stage she was on needed is judged as it stands
    // (LessonRun::ended). Nothing before the hand-over or once over.
    void stop_the_attempt(bool flight_over);

    // **For a test that watches a stall's recovery**: the instructor leaves
    // her this long in the stall before asking for the recovery; and keeps
    // the demonstration going past the lesson's end for as long as `showing`
    // says so, before handing over. `recovering` is whether it has asked.
    void leave_in_the_stall(double seconds);
    void keep_showing_while(std::function<bool()> showing) { showing_ = std::move(showing); }
    bool recovering() const { return recovering_; }

    // **A circuit's pattern**, once she is joined to it at 650 ft (nothing
    // before, and nothing for any other lesson), and whether she has been
    // given to the approach autopilot for final.
    const GoAroundCircuit* pattern() const { return pattern_ ? &*pattern_ : nullptr; }
    bool on_the_approach() const { return approach_flown_; }
    // **For a test that flies a circuit with a fault in it**: called with
    // each step's pattern modes, before the autopilot is given them, round
    // the pattern up to final.
    void fly_the_pattern_with(std::function<void(AutopilotModes&)> fault) {
        fault_ = std::move(fault);
    }

private:
    void begin(const Lesson& lesson, const LessonFigures& figures);
    void begin_in_the_air(double agl_ft, double flaps);
    void put_on_the_threshold();
    void put_on_the_approach();
    void make_controller(const Controls& held);
    void instruct();
    // From the runway, once she is on it (and settled, a flying boat).
    void begin_from_the_runway();
    // Handed to her for her own turn, once put back (and settled).
    void hand_over_put_back(const Controls& held);

    std::filesystem::path data_;
    CatalogueEntry entry_;
    Runway runway_;
    LessonSpeeds speeds_;
    // Its own, built here, or none where the aircraft and its controller
    // are an owner's; either way flown through the two below.
    std::unique_ptr<Aircraft> own_aircraft_;
    std::unique_ptr<Controller> own_controller_;
    Aircraft* aircraft_ = nullptr;
    Controller* controller_ = nullptr;
    // Where the controller is made, while the lesson begins.
    std::unique_ptr<Controller>* making_ = nullptr;
    // Where it lives, the owner's or its own: made afresh there when she is
    // put back for her own turn.
    std::unique_ptr<Controller>* slot_ = nullptr;
    LessonRun run_;
    LessonRun attempt_;
    bool attempt_stopped_ = false;
    bool put_back_ = false;
    bool fail_put_back_ = false;
    bool attempt_wrecked_ = false;
    std::size_t attempt_flown_ = 0;
    Demonstration demonstration_ = Demonstration::turns;
    Part part_ = Part::settling;
    std::string loading_;
    std::uint32_t loads_ = 0;
    std::vector<double> tanks_at_load_lbs_;
    void loaded();
    std::int64_t tick_ = 0;
    std::int64_t settle_until_ = 0;
    // **A flying boat settling afloat in the owner's steps**, and what
    // follows it: the lesson's beginning, or the hand-over for her turn.
    enum class Afloat { none, before_the_lesson, before_her_turn };
    bool settle_in_steps_ = false;
    Afloat afloat_ = Afloat::none;
    std::int64_t afloat_until_ = 0;
    std::optional<DepartureSpeeds> departure_;
    std::int64_t handed_over_at_ = -1;
    // In the air: where she began, and what the autopilot was first asked.
    double start_heading_deg_ = 0.0;
    double climb_fpm_ = 600.0;
    // A stall: recovering. A climb: descending. Both once, on the stage.
    bool recovering_ = false;
    std::int64_t dawdle_steps_ = 0;
    std::int64_t stalled_at_ = -1;
    std::function<bool()> showing_;
    bool descending_ = false;
    // A circuit.
    std::optional<GoAroundCircuit> pattern_;
    CircuitEntry joined_;
    ApproachSpeeds approach_;
    bool climbing_out_ = true;
    bool approach_flown_ = false;
    std::function<void(AutopilotModes&)> fault_;
    double flown_flaps_ = 0.0;
};

} // namespace glideslope::sim
