#pragma once

// The flight screen: one aircraft, standing on or flying over the DEM, seen
// from its cockpit, with the HUD.

#include "audio/heard.hpp"
#include "gfx/aircraft.hpp"
#include "gfx/hud.hpp"
#include "gfx/parts.hpp"
#include "gfx/scene.hpp"
#include "net/state.hpp"
#include "sim/aircraft.hpp"
#include "sim/catalogue.hpp"
#include "sim/checklist_run.hpp"
#include "sim/controller.hpp"
#include "sim/navigator.hpp"
#include "sim/pacing.hpp"
#include "sim/prediction.hpp"
#include "gfx/sky.hpp"
#include "frontend/own_words.hpp"
#include "frontend/same_air.hpp"
#include "net/messages.hpp"
#include "world/dem.hpp"
#include "world/download.hpp"
#include "world/runway_ground.hpp"
#include "world/geoid.hpp"
#include "world/weather.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <map>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace glideslope::client {

inline constexpr double weather_refresh_seconds = 15 * 60.0;

struct FlightStart {
    // The aircraft, by its id in the catalogue (sim/catalogue.hpp).
    std::string aircraft = "c172p";
    // **What she is loaded as**: a loading her figures file names, by its
    // name - a server's, or `--loading` - or empty for her model's own.
    std::string loading;
    double latitude_deg = -33.9461; // over Sydney airport
    double longitude_deg = 151.1772;
    double height_m = 1000.0; // above the WGS84 ellipsoid
    double heading_deg = 160.0;
    // Calibrated; by default, the catalogue's for the aircraft.
    std::optional<double> airspeed_kts;
    // Standing on the ground at the latitude and longitude, its wheels down,
    // rather than flying - the height is then the ground's.
    bool on_ground = false;
    // The flaps it starts with, 0 up to 1 fully down: a server's aircraft's,
    // joined on final with the landing flap out.
    double flaps = 0.0;
    // The attitude it starts at in the air, degrees: level by default.
    double pitch_deg = 0.0;
    double roll_deg = 0.0;
    // **Trimmed level, wings and all, in her own air**, as a server starts a
    // player: for a start in the air, flown alone, its attitude not given.
    // Untrimmed, as every flight alone was until 2027-01-02, a C172P left
    // alone pitched up past 25 degrees in her first five seconds.
    bool trim = false;
    // The airfield - its ICAO code - whose reported weather the flight is flown
    // in; empty for the standard atmosphere with no wind; or `around`
    // (weather_around), the stations around her wherever she goes.
    std::string weather_station;
    // With `around`, how far she flies before the stations around her are
    // looked for again (world::restation_m, but for a test).
    double restation_m = world::restation_m;
    // Microbursts put into that weather, for as long as each lasts.
    std::vector<world::Microburst> microbursts;
    // How often that weather is fetched again, in seconds of the flight: a
    // test's, to have a refresh under way without flying 15 minutes first.
    double weather_refresh_s = weather_refresh_seconds;
    // Flown by the AI from the first step: holding what the aircraft is doing,
    // or flying `plan` - from the plan's start, if it has one, rather than the
    // position above. A plan's altitudes are above sea level.
    bool autopilot = false;
    std::optional<sim::FlightPlan> plan;
};

// **An aircraft's axes**, from where it is and how it is pointing: the body's
// forward, right and down in the Earth-centred frame, and its position.
struct Axes {
    world::Ecef forward;
    world::Ecef right;
    world::Ecef down;
    world::Ecef position;
};
Axes axes_at(const world::Ecef& position, double heading_deg, double pitch_deg,
             double roll_deg);

// **An aeroplane's visual model and where it sits on it**, by its catalogue
// id, or nothing where it ships none - FlightGear has no Learjet 35A, and
// docs/ASSETS.md says so. A model with no alignment is a mistake, and throws.
//
// With the model come its livery and its control surfaces, from
// data/models/<id>.livery and <id>.surfaces (gfx/parts.hpp): `parts` is the
// model painted and cut into its body and a part for each surface, drawn
// turned about `hinges[i]` by `surfaces[i]`'s deflection. A model without
// either file is a mistake too.
struct Visual {
    gfx::Model model;
    gfx::ModelAlignment alignment;
    gfx::Livery livery;
    std::vector<gfx::Surface> surfaces;
    std::vector<gfx::Hinge> hinges;
    // **Which of a state update's surfaces each of `surfaces` is turned by**
    // (net::carried_surface_properties), drawn as another aircraft: a
    // surface whose property a state update does not carry is refused as
    // the model is read.
    std::vector<std::size_t> carried;
    gfx::ModelParts parts;
};
// Each surface's deflection, radians, for another aircraft whose updates
// put its carried surfaces at `carried_rad`.
std::vector<double> carried_angles(const Visual& visual,
                                   const std::array<double, net::carried_surfaces>& carried_rad);
std::optional<Visual> visual_of(const std::filesystem::path& data, const std::string& id);

// The unit vector towards the sun over an aircraft placed so, in ECEF: what
// its draws are lit by.
world::Ecef sun_over(const gfx::Placement& placement);

// **Where an aeroplane's model and its pilot's eye are**, read from its flight
// model: the visual reference point from the centre of gravity, and the eye
// from the reference point, each along the body's axes - forward, right and
// down - in metres. What a state update gives of another aircraft is its
// centre of gravity; this is what puts its model, and a rider's eye, where its
// own client has them.
struct ModelGeometry {
    std::array<double, 3> reference_from_centre{};
    std::array<double, 3> eye_from_reference{};
};
ModelGeometry geometry_of(const std::filesystem::path& data, const sim::CatalogueEntry& entry);

// **Where another aircraft's model goes**: its centre of gravity moved to its
// visual reference point, and by its model's alignment - as its own client
// places it.
gfx::Placement placement_of(const world::Ecef& centre, double heading_deg,
                            double pitch_deg, double roll_deg,
                            const gfx::ModelAlignment& alignment,
                            const ModelGeometry& geometry);

inline constexpr double weather_blend_seconds = 5 * 60.0;
// **`--weather around`**: the stations around her, wherever she goes, as a
// server flies them (world::StationSlots), in place of one station.
inline constexpr const char* weather_around = "around";

// **Her pitch against the server's since `Flight::adopt` last began her on
// a law**, joining or taken over (adopt_to_now): the words compared, and
// the worst, degrees. Nothing if it has not. Not within Flight: Clang will
// not default one in an optional of the class it is nested in.
struct PitchOnLaw {
    std::size_t compared = 0;
    double worst_deg = 0.0;
    // The server's step the law was told at, which her prediction's step
    // nought is.
    std::int64_t law_steps = 0;
    // **How far the clocks' difference was from `law_steps`** at the first
    // word compared: what the steps flown on were short by - nought where
    // an input sent now is flown on the server at the step it is here, a
    // round trip where none were flown on.
    std::int64_t clocks_off = 0;
};

// **Where a join's first words were placed**: the server's step of the word
// her prediction began on (`began_steps`) - its step nought - and how far
// the clocks' difference, first known, was from it (`clocks_off`): nought
// where an input sent now is flown on the server at the step it is here,
// the steps owed at her join short by however many it is. As glideslope_cli
// says it (`prediction begun: its clocks' difference, first known, ...`).
struct PlacedAtJoin {
    std::int64_t began_steps = 0;
    std::optional<std::int64_t> clocks_off;
};

class Flight {
public:
    // Loads the aircraft `start` names, from the catalogue in `data`, stands
    // it on the DEM - tiles and the geoid
    // from `cache`, fetched there when missing - and starts it at `start`, in
    // the weather reported now at its station if it names one. Throws if any of
    // that cannot be had.
    //
    // The weather is fetched again every weather_refresh_seconds of the flight,
    // off the simulation's thread, and blended in over weather_blend_seconds; a
    // fetch that fails is reported and the weather kept. Its air rises and
    // sinks over the DEM's terrain 32 km either way along the wind, whose tiles
    // are fetched, as those under the aircraft are, when first needed.
    Flight(const std::filesystem::path& data, const std::filesystem::path& cache,
           const FlightStart& start);

    // The aircraft flown, from the catalogue.
    // Whether it started --on-ground afloat, a seaplane on water.
    bool afloat_at_start() const {
        return afloat_at_start_;
    }

    const sim::CatalogueEntry& aircraft() const {
        return aircraft_entry_;
    }
    // **What her trim at her start found** (FlightStart::trim), for the
    // pilot's controls to begin at, as a server's are kept: none where she
    // was not trimmed.
    const std::optional<sim::Controls>& held_at_start() const {
        return held_at_start_;
    }

    // One step, with the pilot's controls - which fly the aircraft unless the
    // AI does. Each waypoint of a plan the AI passes is printed as it is
    // passed: how close it came, and at what altitude.
    void step(const sim::Controls& controls);

    // **Flown on a server.** `adopt` puts the aircraft where the server says
    // it is - position, attitude, velocity and rates - and from then on each
    // step is a prediction (sim::Prediction), flown on the controls as they
    // were sent and kept under the sequence they were sent with
    // (`set_input_sequence`), until `reconcile` puts it right from the
    // server's word. The AI pilot is not flown on a server: taking it and
    // giving it back there is Phase 7's.
    void adopt(const sim::Motion& motion);
    // **And with her STOVL law's whole state** (`LAW_STATE`), where a law
    // flies her as she is given: the prediction begun on it, at its step.
    // **And with her engines and flight controls as given** (`GIVEN_STATE`),
    // where said: put on her before the law's state is, and her
    // accelerations settled on her motion (`put_given`).
    void adopt(const sim::Motion& motion, const std::optional<net::LawState>& law,
               const std::optional<net::GivenState>& given = std::nullopt);
    // **Joined on a law, and flown to now on what the server holds her on**:
    // `steps` of `held`, before her first input, from her law's step - the
    // steps the server flew her on her held levers while this client built
    // her flight. Begun at the law's step and flown no further, her law ran
    // seconds behind the server's (docs/status/
    // 2026-12-14-the-f35b-window-join-measured.md). Kept for the words about
    // them, not counted in the error. Nothing while not predicting.
    void fly_held_on_law(std::size_t steps, const sim::Controls& held);
    // **Taken back or over on a law, and flown to now**: begun on it as above,
    // then through the inputs of the steps gone by here since the one it was told
    // at (frontend::steps_owed_on_law). Begun there and flown no further, her
    // law ran a round trip behind the server's. How many steps were flown on;
    // none without a law, or where the input the server counts from began
    // longer ago than the steps kept.
    // **Taken over**, she has `given` put on her first, and the steps of the
    // inputs sent before the take-over are flown on what the server holds her
    // on until the next (`held`): those inputs were the aircraft left's.
    std::size_t adopt_to_now(const sim::Motion& motion, const std::optional<net::LawState>& law,
                             const std::optional<net::GivenState>& given = std::nullopt,
                             const std::optional<sim::Prediction::HeldUntil>& held = std::nullopt);
    // **The steps gone by in the flight this one replaces**, another
    // aeroplane taken over: the same inputs, sent by the same client.
    void gone_by_from(const Flight& left) { gone_by_ = left.gone_by_; }
    // **A tick on a server not flown here**, the AI having her: its input
    // kept for `adopt_to_now`.
    void let_pass(const sim::Controls& controls) { note_gone_by(controls); }
    const std::optional<PitchOnLaw>& pitch_on_law() const { return pitch_on_law_; }
    // **Her join's first words placed against the word begun on**, server
    // step `began_steps` (PlacedAtJoin): measured from the first word
    // compared, once the clocks' difference is known. Let go at a take-over.
    void place_join_from(std::int64_t began_steps) {
        placed_at_join_ = PlacedAtJoin{began_steps, std::nullopt};
    }
    const std::optional<PlacedAtJoin>& placed_at_join() const { return placed_at_join_; }
    // **Another aircraft taken over while this one was predicted**, as the
    // server had it at `server_steps`: flown on to now through the inputs
    // since, by the prediction's clocks' difference, which is kept
    // (sim::Prediction::adopt). Not predicting, it is `adopt` above.
    // **Her flaps where `flaps_at` says**, where given: the server's word
    // on them (net::Watched::flaps_at), put on her at that step - the
    // aircraft left behind's were hers, an S.23's motor winding them.
    // Returns how many steps it flew on (sim::Prediction::adopt), none
    // where it only put her there.
    // **And held, where given, on what the server holds her on until this
    // client's next input** (sim::Prediction::HeldUntil): the steps flown
    // on from her word, and those flown after on an input sent before the
    // take-over, are flown on it, as the server flies them.
    std::size_t adopt(const sim::Motion& motion, std::uint64_t server_steps,
                      std::optional<double> flaps_at = std::nullopt,
                      const std::optional<sim::Prediction::HeldUntil>& held = std::nullopt,
                      const std::optional<net::GivenState>& given = std::nullopt);
    // **Her engines and flight controls put where the server said**
    // (`GIVEN_STATE`, sim::Aircraft::set_replay_state) and her accelerations
    // settled on her motion: false, said, for a state of another model.
    bool put_given(const net::GivenState& given);
    // **The same for a prediction begun afresh at a take-over** (the other
    // `adopt`s): what it flies on an input sent before it, until a later
    // one (sim::Prediction::held_until_after). Nothing while not predicting.
    void held_until_after(const sim::Prediction::HeldUntil& held) {
        if (prediction_) {
            prediction_->held_until_after(held);
        }
    }
    // **Her flaps put where the server says they are** (sim::Aircraft::
    // put_flaps_at), before a prediction is begun from its word (`adopt`):
    // taken back from the AI, she had the flaps she was handed over with,
    // and the S.23's motor had wound the server's on since.
    void begin_flaps_at(double flaps_at) { aircraft_->put_flaps_at(flaps_at); }
    // Where her flaps are now, 0 up to 1 down over their travel
    // (sim::Aircraft::flaps_at); none where her model has no flaps.
    std::optional<double> flaps_at() const { return aircraft_->flaps_at(); }
    // **Loaded otherwise, as the server says** (`AIRCRAFT`'s loading, as a
    // lesson loads her): the loading her figures in `data` name `name` put
    // on her where she is, and a prediction begun again from there - the
    // steps it holds were flown, and would be flown again, at the old one's
    // tanks. What she weighs now, and the fuel burned since her flight
    // began from the tanks the loading does not name - no message says a
    // tank's contents, so those are as she burned them - or nothing where
    // her figures name no such loading, and she is left as she was.
    struct Loaded {
        double weight_lbs = 0.0;
        double burned_lbs = 0.0;
    };
    std::optional<Loaded> load(const std::filesystem::path& data, const std::string& name);
    // **Her tanks as the server says they are** (`AIRCRAFT`'s since version
    // 24): each put on her, and a prediction begun again from there, as
    // `load` begins one - the steps it holds were flown at the old tanks -
    // unless every tank already held what it is told. What she weighs then,
    // and whether a tank changed; nothing, and she is left as she was,
    // where the server names another count of tanks than her model has, or
    // a tank holding more than it can - the server's data, not hers.
    // (Finite and not below nought, the message's reader has seen to.)
    struct Tanked {
        double weight_lbs = 0.0;
        bool changed = false;
    };
    std::optional<Tanked> put_tanks(const std::vector<double>& tank_lbs);
    // What she weighs now, as loaded - empty, on board and her fuel.
    double weight_lbs() const { return aircraft_->loaded_weight_lbs(); }
    // **What the server holds her on until her first input**, as her levers
    // say it, put on her before the prediction's first step
    // (sim::Prediction::held_by_server). Nothing while not predicting.
    // **Kept, and put on every prediction begun again** (`adopt`): the first
    // word of her own after joining begins the prediction anew, and one
    // begun from nothing made her STOVL law on a pitch trim of nought where
    // the server's flew the trim it had held her on (docs/status,
    // 2026-10-29). Forgotten at a take-over, a take-back from the AI and a
    // prediction let go of: what she was held on at joining is not what she
    // flies after any of them.
    void held_by_server(const sim::Controls& held, std::optional<double> held_trim) {
        held_ = Held{held, held_trim};
        if (prediction_) {
            prediction_->held_by_server(held, held_trim);
            begun_on_held_ = true;
        }
    }
    void forget_held() { held_.reset(); }
    // Whether the prediction now flying was begun on those levers: said for
    // a test that a take-back or a restart does not put them back.
    bool begun_on_held() const { return begun_on_held_; }
    // **The pitch trim her prediction's STOVL law flies her on**, which the
    // law keeps from the controls it was made from; none while no law flies
    // her. For a test to hold against the server's (docs/status, 2026-10-29).
    std::optional<double> stovl_law_pitch_trim() const {
        if (prediction_ && prediction_->laws() && prediction_->laws()->transition()) {
            return prediction_->laws()->pilots_laws().applied.pitch_trim;
        }
        return std::nullopt;
    }
    bool predicting() const { return prediction_ != nullptr; }
    // Whether the prediction knows the clocks' difference yet
    // (sim::Prediction::settled).
    bool clocks_known() const { return prediction_ && prediction_->settled(); }
    // The clocks' difference its newest word was placed by
    // (sim::Prediction::placed_under).
    std::optional<std::int64_t> placed_under() const {
        return prediction_ ? prediction_->placed_under() : std::nullopt;
    }
    void set_input_sequence(std::uint32_t sequence) { sequence_ = sequence; }
    // `engine_stopped` is the server's word that one has, and which: it is
    // stopped here too before the inputs since are flown again
    // (sim::Prediction); `wrecked`, that the aircraft is a wreck, held
    // where the server holds it and not flown (sim::Prediction::hear_wrecked);
    // `stovl_height_asked_ft`, the height the server's STOVL law was asked to
    // hold, and `stovl_carried`, its autopilot's pitch integral and speed
    // held, put on this client's where one flies her (sim::Prediction); and
    // `told`, what of her flight controls the server tells (Aircraft::told).
    // **A prediction gone to a number not finite is let go of**
    // (sim::Prediction::lost): said once for each thing it went to, and the
    // server's motion taken back as on a fresh start (adopt). Whether it was.
    bool let_go_if_lost(const sim::Motion& motion);
    // How many predictions were let go of, and the updates compared since
    // the last (prediction_errors_m).
    std::size_t let_go() const { return let_go_; }
    std::size_t compared_since_let_go() const {
        return prediction_errors_m_.size() - compared_when_let_go_;
    }
    // **A test's NaN** (`--test-nan-at`): the first step its prediction
    // flies at or after tick `tick` is given a NaN elevator, in the
    // prediction's input path only.
    void give_nan_at(std::int64_t tick) { nan_at_ = tick; }
    // And the server's words, as heard, given a NaN for `ticks` ticks -
    // half a second unless a test says (`--test-nan-words-for`) - from
    // `tick` (`--test-nan-words-at`): a word not finite.
    void give_nan_words_at(std::int64_t tick, std::int64_t ticks) {
        nan_words_at_ = tick;
        nan_words_for_ = ticks;
    }
    // The server's motion as heard: given a NaN for a test
    // (`give_nan_words_at`), every word, put right from, begun from or not.
    sim::Motion as_heard(const sim::Motion& motion) const;
    // **Put right from a word already placed** (`place`), once its step has
    // been flown (frontend/own_words.hpp; sim::Prediction::reconcile_placed).
    sim::Prediction::Correction reconcile(const sim::Motion& motion,
                                          std::uint32_t last_applied,
                                          std::optional<std::uint64_t> placed_at,
                                          std::optional<int> engine_stopped = std::nullopt,
                                          bool wrecked = false,
                                          std::optional<double> stovl_height_asked_ft = std::nullopt,
                                          const sim::Transition::Carried& stovl_carried = {},
                                          const std::vector<double>& told = {});
    // **The prediction error**, as glideslope_cli measures it: where the
    // server says the aircraft was at a step against where this client had
    // flown it to by then, for each word heard once the clocks' difference
    // was known. One a word, oldest first.
    const std::vector<double>& prediction_errors_m() const { return prediction_errors_m_; }
    // **A word read, placed**: its clocks' difference taken, and the step of
    // this client's it is about (sim::Prediction::hear_clock) - nothing
    // before the difference is known, or while not predicting.
    std::optional<std::uint64_t> place(std::uint32_t last_applied, std::size_t steps_into,
                                       std::uint64_t server_steps);
    // The steps its prediction has flown (sim::Prediction::steps).
    std::uint64_t steps_flown() const { return prediction_ ? prediction_->steps() : 0; }
    // **A word held against where this client had flown by its step**
    // (glideslope_cli's measure, frontend/own_words.hpp), and the steps
    // before it forgotten. A word not finite as heard - the server's, or a
    // test's (`give_nan_words_at`) - measures nothing, and is said so.
    // Held against the step flown under the clocks' difference the word's
    // own step maps to (sim::Prediction::compared_at), `at_step` where the
    // prediction cannot say.
    frontend::Held compare(const sim::Motion& motion, std::uint64_t at_step,
                           std::uint64_t server_steps);
    // The clocks' difference alone, from a word not reconciled from and not
    // compared - one about another aircraft, taken over but not yet flown
    // (sim::Prediction::hear_clock).
    void hear_clock(std::uint32_t last_applied, std::size_t steps_into,
                    std::uint64_t server_steps);
    // **The pace its ticks are flown at, steered to the server's**
    // (sim::Pacing) by the prediction's clocks' difference once it is known,
    // and before then at `rate`, the session clock's fit, when there is one.
    // `local_s` is this machine's clock as the word was heard.
    void pace_by_clocks(double local_s, std::optional<double> rate);
    // As a fraction of this machine's clock: what the frame loop flies by.
    double pace() const { return pacing_.pace(); }
    // **The paced time flown in `dt` of this machine's** (sim::Pacing::
    // flown_in): a gap without a word flown at the pace the loop learnt, not
    // the one it steers by - what the frame loop flies by.
    double flown_in(double dt) const { return pacing_.flown_in(dt); }
    // **Input `sequence`, stamped as it leaves** (frontend::stamp_sent), with
    // `steps_owed` of this frame's ticks not yet flown; the step it names on
    // the wire, or `net::step_not_said` without a prediction.
    std::uint32_t sent(std::uint32_t sequence, std::uint64_t steps_owed);

    // Hands the aircraft to the AI - flying what is left of the plan, if any
    // is - or back to the pilot (sim/controller.hpp).
    void swap_pilot();
    bool ai_flying() const {
        return controller_ && controller_->flying() == sim::Controller::Flying::ai;
    }

    std::int64_t tick() const {
        return tick_;
    }
    sim::AircraftState state() const {
        return aircraft_->state();
    }

    // **Where its centre of gravity is, and how fast it moves there**, over
    // the Earth, in the Earth-centred frame: m and m/s.
    world::Ecef centre() const { return axes().position; }
    std::array<double, 3> velocity_ecef_mps() const;

    // The camera for a view of the aircraft: the cockpit looks out along the
    // nose from the pilot's eye, and the others stand off around it.
    // `orbit_rad` is where the orbit has got to, and only it uses that.
    gfx::Camera camera(gfx::View view, double orbit_rad = 0.0) const;

    // The aircraft's visual model, or null where it ships none - FlightGear
    // has no Learjet 35A, and docs/ASSETS.md says so.
    const gfx::Model* model() const {
        return visual_ ? &visual_->model : nullptr;
    }
    // That model with its livery and its surfaces (Visual), or null.
    const Visual* visual() const {
        return visual_ ? &*visual_ : nullptr;
    }
    // **Each surface's deflection now**, in radians, as the flight model
    // reports it - the property its .surfaces line names - in the order of
    // visual()->surfaces. Empty without a model.
    std::vector<double> surface_angles_rad() const;

    // Where that model goes: its origin - the flight model's visual reference
    // point moved by the alignment in assets/models/alignment.txt - and the
    // body's axes there. Meaningless without a model.
    gfx::Placement model_placement() const;

    // How far the model reaches from its origin, in metres: what the outside
    // views stand off by. Zero without a model.
    double model_radius() const {
        return model_radius_;
    }

    // The unit vector towards the sun in the body frame: it turns as the
    // aircraft does, and the shot says it, so a test of the light drawn
    // knows where the sun was.
    world::Ecef sun_in_body() const;

    gfx::HudReadings hud() const;
    // **What the mix is told of her** (audio/heard.hpp), by her sound set.
    audio::Heard heard(const audio::SoundSet& sounds) const {
        return audio::heard_of(*aircraft_, sounds);
    }
    // Where the controls are, as the flight model has them.
    gfx::ControlsShown controls_shown() const;
    // The geoid's height above the ellipsoid where it is, in metres: what
    // turns another aircraft's height into one above the sea.
    double geoid_m(double latitude_deg, double longitude_deg) const;

    // **The checklist on screen.** The aircraft's own lists are loaded with
    // it; `show_checklist` says which phase's is on screen, and from then on
    // it ticks itself as the aeroplane flies. Nothing shows until it is
    // asked for.
    void show_checklist(sim::Phase phase);
    void hide_checklist();
    // Which phase is showing, or nothing.
    std::optional<sim::Phase> showing_checklist() const;

    // Whether a refresh of the weather is under way now: asked for, and not
    // yet answered or given up. A test quitting mid-refresh reads it at the
    // moment it quits, so that it knows the refresh was there to be quit.
    bool refreshing_weather() const {
        return (next_weather_.has_value() && !next_weather_->done()) ||
               (stations_around_ && stations_around_->looking());
    }
    // **The air she flew of the stations around her** (`--weather around`;
    // frontend::AirFlown), said as a flight is quit; empty without them.
    std::string air_flown() const {
        return stations_ && air_flown_.steps() > 0 ? air_flown_.said() : std::string();
    }

    // The weather report flown in now, or null without one; and where its
    // station is, for drawing its sky.
    const world::WeatherReport* weather_report() const;
    // **The server's weather** (REQUIREMENTS.md 6.3): the air a session
    // makes of what its server says (frontend::HeardAir, kept by Online for
    // the whole session, so that a flight made since - another aeroplane
    // taken over - flies every change the server is still blending, not
    // the newest of each slot). Flown and drawn in place of any of this
    // flight's own, on the session's `clock` until a prediction's step says
    // when it is; from the first, this flight fetches no weather of its own.
    // Given again each frame: only a new air, or its first stations, changes
    // what the aircraft flies.
    void fly_server_air(std::shared_ptr<const frontend::HeardAir> air,
                        std::function<double()> clock);
    // **The server's stations as this flight flies them** (`fly_server_air`):
    // null before it has flown any.
    const std::shared_ptr<world::StationSlots>& server_stations() const {
        return server_stations_flown_;
    }
    // The geoid this flight's ground stands on, for the server's air.
    const std::shared_ptr<const world::Geoid>& geoid() const { return geoid_; }
    // The ground the air is flown over (frontend::air_ground).
    world::GroundAt air_ground() const {
        return frontend::air_ground(collision_, air_tiles_, geoid_.get());
    }
    // Where its thermals do not rise from (frontend::air_water).
    world::WaterAt air_water() const {
        return frontend::air_water(collision_, air_tiles_, geoid_.get());
    }
    gfx::Station weather_station() const;
    // **Each report's share of the air where she is**, now (weather_time_s):
    // what the sky is drawn of, each report's by its share - every station's
    // she flies, and every report each blends from (world::ReportShare).
    std::vector<world::ReportShare> sky_shares() const;
    // Where a report's station is, for drawing its sky.
    gfx::Station station_of(const world::WeatherReport& report) const;

    // Simulation time, seconds.
    double time_s() const {
        return aircraft_->state().sim_time_s;
    }

    // **The time the weather is drawn at**, seconds: on a server the
    // session's, which its air is flown on (fly_server_air), so that every
    // client draws its cloud where the others do; alone, simulation time.
    double weather_time_s() const;

    // The aircraft's altitude above sea level - the geoid - in feet. The
    // simulation's is above the WGS84 ellipsoid, on which the DEM's ground is
    // set: at Sydney the two are 72 ft apart.
    double sea_level_ft() const;

    // One line of the state at this tick, for --trace: its altitude above sea
    // level as alt_ft, and above the ellipsoid as ell_ft.
    std::string trace() const;

private:
    void refresh_weather();
    // A report's runway states laid on its station's runways once they are
    // had (frontend::StationRunways): looked at every frame, never waited
    // for. Its own weather only: the server's says its runways itself.
    void lay_runways_when_had();
    void report_navigation();

    // The body's axes in ECEF - forward, starboard and down - and the
    // aircraft's position, which JSBSim reports at its centre of gravity.
    Axes axes() const;
    // A structural point, in the body frame relative to the model's origin.
    std::array<double, 3> from_model_origin(const char* what) const;

    world::Fetch fetch_;
    std::unique_ptr<world::DemCoverage> coverage_;
    std::unique_ptr<world::DemTiles> tiles_;
    // Shared with the server's air a session keeps (Online), which outlives
    // a flight.
    std::shared_ptr<const world::Geoid> geoid_;
    // The DEM, with every runway its own surface (world/runway_ground.hpp): the
    // ground the server's aircraft meet, which this one's prediction must too.
    std::shared_ptr<world::CollisionGround> collision_;
    // Its tiles for the air, fetched ahead (frontend::air_ground).
    std::shared_ptr<world::TilesAhead> air_tiles_;
    sim::CatalogueEntry aircraft_entry_;
    // The visual model, read once, and where it sits on this aeroplane.
    std::optional<Visual> visual_;
    gfx::ModelAlignment alignment_;
    double model_radius_ = 0.0;
    bool afloat_at_start_ = false;
    std::unique_ptr<sim::Aircraft> aircraft_;
    // Each fuel tank's contents as her flight began, pounds.
    std::vector<double> tanks_at_start_lbs_;
    // Made at the first step, from the pilot's controls then.
    std::unique_ptr<sim::Controller> controller_;
    // How she lands and takes off, for a landing flown by hand and handed to
    // the AI on its roll and a take-off handed over at lift-off
    // (sim::her_figures, `Controller::told`).
    sim::HerFigures figures_;
    // On a server: the prediction, and the sequence of the inputs being flown.
    std::unique_ptr<sim::Prediction> prediction_;
    // What the server held her on until her first input (held_by_server).
    struct Held {
        sim::Controls controls;
        std::optional<double> trim;
    };
    std::optional<Held> held_;
    std::optional<sim::Controls> held_at_start_;
    bool begun_on_held_ = false;
    // What each prediction let go of went to, said once (let_go_if_lost).
    std::set<std::string> said_lost_;
    std::size_t let_go_ = 0;
    std::size_t compared_when_let_go_ = 0;
    std::int64_t nan_at_ = -1;
    std::int64_t nan_words_at_ = -1;
    std::int64_t nan_words_for_ = 0;
    bool loss_counted_ = false;
    // Where each step flown forward left the aircraft, and whether the
    // clocks' difference was known then (`prediction_errors_m`).
    struct Predicted {
        std::uint64_t step = 0;
        std::array<double, 3> where{};
        bool counted = false;
        double pitch_deg = 0.0; // frontend::pitch_of
    };
    std::deque<Predicted> predicted_at_;
    // **The input of each step gone by on a server, whoever flew her**
    // (`step`, `let_pass`), the newest last, as many as a prediction keeps:
    // what one begun on a law told is flown to now on.
    struct GoneBy {
        std::uint32_t sequence = 0;
        sim::Controls controls;
    };
    std::deque<GoneBy> gone_by_;
    void note_gone_by(const sim::Controls& controls);
    std::optional<PitchOnLaw> pitch_on_law_;
    std::optional<PlacedAtJoin> placed_at_join_;
    std::vector<double> prediction_errors_m_;
    sim::Pacing pacing_;
    std::uint32_t sequence_ = 0;
    bool start_with_ai_ = false;
    // The plan, its altitudes above the ellipsoid as the aircraft's are, and
    // how far along it the AI has flown: the waypoints passed, the closest the
    // next has come, and the altitude there.
    std::optional<sim::FlightPlan> plan_;
    std::size_t passed_ = 0;
    std::size_t handed_from_ = 0; // the waypoint the AI's plan began with
    double closest_m_ = std::numeric_limits<double>::infinity();
    double altitude_there_ft_ = 0.0;
    bool plan_flown_ = false;
    std::int64_t tick_ = 0;
    // The aircraft's checklists, and the one being worked through. A run is
    // kept whether or not one is showing, so that turning to a phase shows
    // what the aeroplane has already done rather than an empty list.
    std::optional<sim::ChecklistRun> checklist_;
    bool checklist_showing_ = false;
    std::string weather_station_;
    double weather_refresh_s_ = weather_refresh_seconds;
    std::vector<world::Microburst> microbursts_;
    std::shared_ptr<world::ReportedWeather> weather_;
    std::optional<frontend::StationRunways> station_runways_;
    // The server's air, once it has said any (`fly_server_air`), and the
    // stations of it this aircraft flies; null before.
    std::shared_ptr<const frontend::HeardAir> server_air_;
    // The session's clock it was last given, which its weather is drawn on.
    std::function<double()> session_clock_;
    std::shared_ptr<world::StationSlots> server_stations_flown_;
    double weather_fetched_at_s_ = 0.0;
    // Last, so that a fetch still under way is given up, and waited for,
    // before anything it could reach is destroyed.
    std::optional<world::WeatherFetch> next_weather_;
    // **The stations around her** (`--weather around`): flown as
    // glideslope_server flies them (world::StationSlots), found again as
    // world::StationsAround says, and the air she flew of them.
    std::shared_ptr<world::StationSlots> stations_;
    std::unique_ptr<world::StationsAround> stations_around_;
    frontend::AirFlown air_flown_;
    // Where she is, for the stations around her.
    std::pair<double, double> place() const;
};

} // namespace glideslope::client
