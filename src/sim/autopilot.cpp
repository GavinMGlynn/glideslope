#include "sim/autopilot.hpp"

#include "sim/departure.hpp"
#include "sim/fixed_step.hpp"
#include "sim/turn_laws.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace glideslope::sim {

namespace {

constexpr double dt = 1.0 / static_cast<double>(steps_per_second);

// Heading to bank: a degree of bank for each degree off, 25 at most, moving
// at 5 degrees a second (bank_per_degree_off, bank_rate_degps and
// most_bank_deg, sim/turn_laws.hpp and sim/plan.hpp).
// **But no more bank than the aeroplane can sustain.** A level turn needs
// its weight over the cosine of the bank in lift, and the induced drag that
// lift costs grows with its square, so a turn wants power a straight line
// does not. Near its ceiling a light aeroplane has little to spare: the
// altitude hold keeps the height by pitching up, the speed bleeds away, and
// at twenty-five degrees a Cessna 182 turning once round near its ceiling
// slowed from 82 knots to 60, onto the back of its drag curve.
//
// So **while the throttle can give no more, a turn may spend 3 knots of the
// aeroplane's energy and then no more**: from there the bank the heading may
// ask for is what holds the energy - its height and its airspeed together -
// where it is, found by an integral on how far the energy is from there and
// how fast it is going, never below 10 degrees. The energy is counted from
// when the wings leave level, so what the throttle made up before it reached
// its stop is not spent twice. When the throttle has more to give, or the
// wings come level, the limit goes back to 25 degrees at 5 degrees a second,
// so in every other flight nothing here binds.
//
// The energy is Lambregts' total energy (Vertical flight path and speed
// control autopilot design using total energy principles, AIAA 83-2239), and
// the rule is the sustained turn's: how much load factor - how much bank - an
// aeroplane holds without losing height or speed is set by the power it has
// in excess (Hurt, Aerodynamics for Naval Aviators, NAVWEPS 00-80T-80).
// Airliners' flight guidance limits bank by fixed schedules instead - the
// A320's reduced at low speed and with an engine out - and light aircraft
// autopilots by a fixed limit (22 degrees for Garmin's GFC 700); this finds
// the limit from what the aeroplane is doing, because nothing tells the
// autopilot its power.
constexpr double least_sustained_bank_deg = 10.0;
constexpr double turn_may_spend_fps = 3.0 * 1852.0 / 3600.0 / 0.3048;
constexpr double bank_per_energy_ft = 0.05;   // degrees a second, per foot
constexpr double bank_per_energy_fpm = 0.02;  // degrees a second, per ft/min
constexpr double banked_deg = 5.0;            // a turn, rather than wings level
constexpr double energy_filter_s = 1.0;
constexpr double throttle_stop = 0.999;
constexpr double g_fps2 = 32.174;
// And the bank a heading needs held - against the propeller's slipstream and
// torque - found by an integral within 10 degrees of it, 5 degrees at most.
constexpr double bank_integral_per_degree = 0.1;
constexpr double bank_integral_within_deg = 10.0;
constexpr double most_bank_integral_deg = 5.0;
// Bank to aileron, and the roll rate's damping.
constexpr double aileron_per_degree = 0.04;
constexpr double aileron_per_degps = 0.02;
// An aileron offset at engaging, fading over two seconds.
constexpr double offset_fade_s = 2.0;
// The aileron the bank needs held, found by an integral: a tenth of the
// proportional gain a second, so it settles over about ten seconds, well
// slower than the roll; never more than a quarter of the travel.
constexpr double aileron_trim_per_degree = 0.004;
constexpr double most_aileron_trim = 0.25;
// The bank asked counts as steady, for that integral, unless it falls
// towards level faster than this, degrees a second (below).
constexpr double steady_bank_degps = 0.5;
// Wings level asked, the integral is gone within this, seconds, from its
// most (below).
constexpr double aileron_trim_level_s = 1.0;
// The ball to rudder.
constexpr double rudder_per_degree = 0.1;
// **The sideslip's integral** holds the rudder a steady sideslip needs, at
// 0.05 of travel a second per degree (Aircraft::rudder_integral_rate, the
// catalogue's `yaw-damper`). **Slow, the B-2A takes a fifth of that and the
// F-22A a tenth**: the integral lags the sideslip and feeds a swing that
// their rudders there cannot damp - in a 20 kt crosswind the B-2A swung 7.3
// degrees either way at 159 kt and the F-22A 7.8 at 220. At a fifth the B-2A
// holds within 0.6 from 154 kt (at a third, 0.66 at 159); the F-22A, a tenth
// with three times the yaw damper (below), within 0.3 from 135, where with
// either alone she still swung up to 190. Not every aircraft's: at a third
// within two degrees of sideslip (2026-10-02) it spun the S.23 in her stall
// lesson.
// **And a yaw damper: the rudder against the yaw rate, washed out over a
// second**, so a steady turn's rate asks nothing of it (the washout of
// Stevens, Lewis and Johnson, Aircraft Control and Simulation, 3rd ed.,
// chapter 4, the yaw damper). The sideslip alone gives the rudder no
// damping, only stiffness, and the rudder moves no faster than a hand (below):
// once a yaw swing asks the rudder for more than a travel a second, the
// rudder lags the sideslip by a quarter of a cycle and feeds the swing. A
// crosswind arriving at once, a 10 to 28 degree sideslip, set it going: in a
// 20 kt crosswind the Cub and the Cherokee at their approach speeds swung 35
// degrees either way every three seconds and never settled, and the Cessnas
// at their cruise 14 (every_light_aeroplane_holds_a_heading_in_a_20_kt_crosswind_and_in_calm_air_without_yawing).
// The Cub's rudder turns it 2.4 times as hard as the 172's, a travel for a
// travel, and the Cherokee's 1.7 times, so for them the swing came soonest.
// 0.03 of travel per degree a second was the least that settled all four;
// this is 0.05 (Aircraft::yaw_damper_per_degps, the catalogue's `yaw-damper`
// where an aircraft says otherwise), and 0.1 settles them as well. The F-22A
// takes 0.15; more does not help the B-2A slow: at 0.15 she swung 8.7
// degrees and at 0.3 13.9.
constexpr double yaw_washout_s = 1.0;
// Altitude to vertical speed: 3 ft/min for each foot off.
constexpr double fpm_per_foot = 3.0;
// Vertical speed to pitch, which moves at 3 degrees a second at most, within
// -10 and 15 degrees.
constexpr double pitch_per_fpm = 0.004;
constexpr double pitch_integral_per_fpm = 0.002;
constexpr double pitch_rate_degps = 3.0;
constexpr double least_pitch_deg = -10.0;
constexpr double most_pitch_deg = 15.0;
// How far short of the climb asked, feet a minute, with the nose at its
// highest, before the speed asked rises for the climb; and how far it may.
constexpr double nose_at_stop_short_fpm = 200.0;
constexpr double most_climb_speed_kts = 40.0;
// **The airspeed on the elevator** (AutopilotModes::speed_on_elevator): at
// full power, the wing held below its stall and the aeroplane asked to sink
// no more than 20 ft/min for each knot it is short of the speed, by the
// vertical speed's own gains. **The speed comes from the engine and from as
// little height as that sink allows**, not from the nose: half a degree of
// nose down for each knot short, which this was until 2026-10-09, dived for
// the speed - a Learjet 35A recovered at her stall warning lost 589 ft
// against her lesson's 350, the B-2A 414 against 300. Held to the sink, the
// B-2A loses 112 and the Learjet 410. **Where the speed will not come so,
// more sink is asked**: 50 ft/min more each second for each knot a second
// the speed gains slower than 0.3 a second, for as long as it does. A
// Mosquito at 20,000 ft with her flaps and gear down, handed over at the
// lesson's entry's end, otherwise settled short of her speed, sinking, and
// never ended the lesson; with it she loses 504 ft.
//
// **It is how a stall is recovered.** Asked for a vertical speed, an aeroplane
// mushing in a stall sinks faster than it is asked to, and the vertical speed
// loop answers by raising the nose - which holds it in the stall. A B-2A left
// thirty seconds at 96 knots, 12 degrees nose up and 30 degrees of alpha,
// sinking 4,100 ft/min, was flown that way from 19,700 ft into the ground.
// Flying the speed instead puts the nose down until the wing is unloaded and
// the speed comes, whatever the height is doing, which is the recovery the
// FAA teaches (Airplane Flying Handbook, FAA-H-8083-3C, chapter 5: reduce the
// angle of attack first, then level the wings, add power as needed, and
// return to the flight path wanted).
//
// **Short of the speed the nose may go below the pitch envelope's floor, as
// far as the flight path and no further than thirty degrees down**, and moves
// at 8 degrees a second rather than 3. Held at ten degrees down, a B-2A sinking
// at thirty degrees of flight path was still at twenty of alpha and came back
// up into it; the pitch that unloads the wing is below the flight path it is
// already on, so it is that path that bounds the nose, not a fixed attitude.
// The nose goes down at 8 degrees a second and comes up at the 3 every mode
// uses; the elevator still moves no faster than a hand.
//
// **The wing is kept a tenth below the angle it stalled at**, which the
// autopilot learns by watching where the lift stopped rising
// (`stall_alpha_deg_`), because a speed alone does not unload a wing that is
// diving fast enough: an A320 past its speed at 27 degrees of alpha was held
// there. A tenth, because what the autopilot learns is a little past what a
// steady stall gives: a Cessna 172P's was 17.2 degrees where the stall test
// measures 16.0, and held at 16.3 she mushed there, short of her speed.
//
// **And below the angle that would pull 1.6 g at the speed it is doing**,
// which is a schedule on the angle of attack, not on the load: the lift
// answers the angle at once, where the load the nose is pulled to lags it.
// The angle is the one now moved by what the lift coefficient is short of
// or over 1.6 g's, along the lift's mean slope up to its peak. An F-15C
// left thirty seconds in her stall, held at 34 degrees of alpha as her speed
// came, pulled 1.90 g without it, and 1.66 with it.
//
// **A pitch above the nose, asked of a stalled wing, is no longer asked**:
// the pitch command comes down to the nose at once while the wing is past
// its stall, where it used to walk down from wherever the entry left it. An
// A320 left thirty seconds in her stall was handed over with the command 16
// degrees above her nose and her elevator full nose-up, and kept it there two
// seconds while she dived from 156 to 166 knots; her wing came back through
// its lift's peak at 178 knots, at 2.18 g. The elevator still moves at a
// hand's pace, so nothing steps.
//
// **The pull-out is held under 1.6 g**, below the 2 g the airworthiness rules
// require with the flaps out (14 CFR 23.345, 25.345): past it the nose goes
// down 10 degrees below where it is for each g over. The aeroplane's response
// lags the command, so what is measured is a little more.
//
// **Once at its speed and unstalled, the nose goes down no faster than any
// mode's 3 degrees a second**: at 8 an F-15C recovered at her warning, 60
// knots past her speed in a zoom, was pushed to less than nothing and lost
// as much height again.
constexpr double sink_per_knot_short_fpm = 20.0;
constexpr double least_gain_kts_per_s = 0.3;
constexpr double sink_per_slow_gain = 50.0; // ft/min a second, for each knot a second slow
constexpr double stall_alpha_kept_below = 0.1;
constexpr double steepest_unload_deg = -30.0;
constexpr double unload_rate_degps = 8.0;
constexpr double pull_out_most_g = 1.6;
// **The power held off while a stalled wing is unloaded, for no longer than
// five seconds**: the longest unload measured across the roster, left thirty
// seconds in the stall, is the F-35B's 3.6 s, and five is that with 40% over.
// **Nor under 1,500 ft above the ground**, the least height the FAA's Private
// Pilot ACS (FAA-S-ACS-6, the stall tasks) has a single-engine aeroplane's
// stall recovered by: lower, the height the power saves is worth more than
// the load it adds.
constexpr double most_unload_s = 5.0;
constexpr double least_unload_agl_ft = 1500.0;
constexpr double pitch_per_g_over = 10.0;
constexpr double past_the_peak_deg = 0.3;
constexpr double above_the_nose_deg = 5.0;
constexpr double stall_trend_s = 0.25;
constexpr double configuration_moved = 0.5; // degrees of flap, or a twentieth of the gear
// Pitch to elevator, the pitch rate's damping, and the trim the integral finds.
constexpr double elevator_per_degree = 0.05;
constexpr double elevator_per_degps = 0.03;
constexpr double trim_rate = 0.02;
// **An upset**: banked past this - 45 degrees, AC 120-111's own definition of
// an upset's bank - the wings are brought level before the nose is raised -
// unload, roll, then pull, the nose-low recovery of the FAA's Airplane Upset
// Prevention and Recovery Training Aid (AC 120-111) - and the
// elevator's trim is not wound on a pitch it cannot have. Pulling in a spiral
// tightens it: a Cessna handed over at 65 degrees of bank, 49 nose down,
// pulled for 20 s with its trim winding up, rolled level only after it, and
// zoomed 400 ft through the height it was held to, to 52 kt.
constexpr double upset_bank_deg = 45.0;
// The bank asked comes back to level this fast in an upset, three times a
// turn's: the aileron it takes still moves no faster than a hand.
constexpr double upset_roll_rate_degps = 15.0;
// **No loop moves a control faster than a pilot's hand: its full travel in a
// second, 1/120 of it in a step.** In ordinary flight none of them comes near
// this and the limit never binds. It binds where the laws are reading a fast
// moving measurement - recovering from a spiral, the rudder's term follows
// sideslip swinging tens of degrees a second - and there it once moved the
// rudder from one stop to the other, 2.0 of travel, in a single frame.
constexpr double a_hands_pace = 1.0 / static_cast<double>(steps_per_second);
// Airspeed to throttle, which moves at a quarter of its travel a second -
// slower than a hand, because an engine does not care to be slammed.
// **Where her throttles reach her engines through a lag, the proportional
// term leads by it** (Aircraft::throttle_lag_s, her figures file's
// `throttle_lag_s`): the speed off less her speed's trend over that time.
// The F-22A's model lags her throttles a second ahead of her engines' own
// spool, and with thrust near her weight the loop swung: round her tightest
// orbit at 197, 222 and 237 KCAS her speed hunted 10 kt peak to peak and her
// throttle 0.08 to 0.99 every 7.5 s. An autothrottle's lead on the speed's
// rate - its acceleration - is the usual answer to an engine that answers
// late: a windshear patent (US 3,955,071) adds a proportional acceleration
// term to its autothrottle for the lead it gives the throttle command. Led
// by 0.5, 1, 2 or 4 s she held all three; 1 s, the lag itself, is written.
// Without a lag the term is not taken at all - not even a NaN trend times
// nought - so no other aircraft moves.
constexpr double throttle_per_knot = 0.08;
constexpr double throttle_integral_per_knot = 0.02;
constexpr double throttle_rate = 0.25;
// **The integral winds unless the throttle is more than a second of its
// travel behind what is asked, or at a stop pushed further.** It used to
// wind only while the throttle was exactly where it was asked to be - the
// rate limit not binding at all - and in rough air the throttle is always
// chasing: at 4,000 ft in moderate turbulence the integral moved in 1 to 2%
// of the steps. The integral is what holds the throttle a speed needs, so,
// frozen, the proportional term held it instead, from a steady error: the
// A380's integral sat at 0.20 while she flew on 0.57, 0.37 of throttle that
// at 0.08 a knot is 4.6 kt slow (she was 5.2 slow, the 747-400 2.6), and
// gear down the drag had hidden most of it. A second behind still holds it
// through a change of speed asked, where the throttle runs to its stop
// seconds behind and an integral wound all that time would overshoot.
// Measured in that air, mean off the speed asked: wound whenever not at a
// stop, with the error clamped to 3, 5 or 10 kt, the A380 -0.50, -0.32,
// -0.30 and the 747-400 -0.41, -0.25, -0.22; wound within a tenth of travel
// behind, -0.51 and -0.59; within a quarter (a second), -0.30 and -0.31.
constexpr double throttle_integral_behind = throttle_rate * 1.0;
// **The throttle does not answer speed the climb has traded for height**
// (Lambregts' total energy, AIAA 83-2239: the throttle for the energy's
// rate, the elevator for how it is shared). Climbing faster than asked she
// slows by g times the excess over her speed, a second, and the airspeed
// loop alone opens the throttle for it, which climbs her faster still: the
// phugoid fed through the engines. So the climb's excess, as the knots it
// would cost in `climb_as_speed_s`, is taken off the speed the throttle
// answers - only its proportional part; the integral still finds the speed
// asked. Holding 200 ft at her take-off flap and gear from the 35 ft screen,
// the A380 - slow, heavy, her thrust a large part of her climb and slow to
// spool - swung 15.6 ft either side at up to 488 ft/min for four minutes
// without it; with the throttle frozen she settled in 43 s, so the speed
// loop was the swing. In a steady climb or level flight, the climb as
// asked, it is nothing.
// **2 s**: unclamped, at 1 s she settles in 62 s, at 2 s in 31, at 4 s in
// 17. 2 s is the least that settles her with the item's minute halved -
// a margin for the drift between machines - and so the least change to
// everything else; 4 s moved the other airliners by up to 1.2 s more and
// was not otherwise measured. Not chosen on the F-22A.
// **No more than 3 kt** (`most_climb_as_kts`): the swing it damps is a knot
// or two, and a climb short by thousands of feet a minute - a capture, or
// an aeroplane sinking behind her power curve - is not this term's to
// answer. Clamped at 3 the A380 settles in 30 s (2 kt, 40 s; 5, 31).
// Unclamped, the F-22A held at 130 kt with her gear down, 10 under her
// slowest and sinking, was held there by it, 240 ft down; clamped she
// departs as she did (test_catalogue.cpp).
// **Not for a light aeroplane, clean: a measured workaround, not a
// principle.** Her speed floor (below) already gives the elevator the
// speed and the throttle all it has when the speed runs short, and the two
// count the same trade twice: with both, a Cherokee handed over near her
// ceiling at her best-climb speed came back to her height in 109 s, past
// the 90 her test allows (85 without the term). Off where the floor can
// bind, she is as she was.
constexpr double climb_as_speed_s = 2.0;
constexpr double most_climb_as_kts = 3.0;
constexpr double fps_per_kt = 1852.0 / 3600.0 / 0.3048;
// **Handed over climbing faster than the climb asked, she is eased down to
// it** (Autopilot::ease_climb), at 25 ft/min a second, rather than stepped:
// a take-off hands a light aeroplane over at full throttle climbing 1,000
// to 1,400 ft/min, and a plan asks 700. Stepped, the nose came down at once
// and the speed ran on while the throttle, held at its stop until the speed
// was past the one asked and then coming back at a quarter of its travel a
// second, caught up: the 182S 2.1 kt over her 82.0. The rate is the
// throttle's integral's: dropping 600 ft/min is about a quarter of a 182S's
// power, and the integral moves the throttle 0.02 a second for each knot
// off, so a quarter takes about 12 s at a knot off - 50 ft/min a second -
// and half that rate keeps it inside a knot. Measured, the 182S 1.1 kt over
// at 25, 1.0 at 15, 1.6 at 50, 2.1 stepped.
constexpr double ease_climb_fpm_per_s = 25.0;

// **A level-off is captured, and held, at 7 ft/min for each foot off**
// (Autopilot::capture), not the plain hold's 3. That 3 closes on its
// height exponentially, as any linear capture law does (US 5,117,362: "an
// exponential capture characteristic of linear controllers"), with a 20 s
// time constant: a take-off with no plan, handed over a tenth of her climb
// short (sim::Departure), was within 2 ft of her height up to 113 s after
// it, and at it after up to 199 s - the Mosquito closed her last 4 ft of
// 650 over 2.7 minutes and 7 nm. A real capture hands over to its hold
// close by: an Airbus's ALT* to ALT within 20 ft (FlyByWire's A32NX
// guidance notes), a Garmin GFC 700's ALTS to ALT at 50 ft (its pilot's
// guide), and the hold has it from there.
// **Why 7.** The lead itself implies 10: taken a tenth of her climb short
// - 0.1 minute of her climb - a capture that starts from her climb without
// a step closes at 10 ft/min a foot, a 6 s time constant. At 10 the
// 787-8's pitch rang - 7 ft past 3,000 and within 2 ft of it only after
// 54 s; at 7 she is within it after 38 s, and every landplane within 64 s
// of her hand-over (5: 77 s). The step at the hand-over is to seven tenths
// of her climb, not three.
constexpr double capture_fpm_per_foot = 7.0;

// **Asked for a height it cannot hold, the height goes and the airspeed
// stays.** With the throttle at its stop the altitude hold can only buy
// height with airspeed, and it used to go on buying: a Cessna 172P asked for
// a height above its ceiling was flown to 46 knots and sinking. So when the
// throttle has no more to give - it is at its stop, or no speed is held and
// the throttle is not the autopilot's to move - and the airspeed, five
// seconds ahead on its trend, would be within a knot of the least it may fly
// at, the climb the altitude hold may ask for is limited, and the limit
// is found by an integral on the airspeed: 30 ft/min a second for each knot
// above the least, and 500 ft/min for each knot it moves. From the climb the
// aeroplane has when it starts, the limit comes down as the speed falls
// towards the least and holds it there, climbing what the aeroplane can at
// that speed or descending, and while it binds the throttle opens to its
// stop; it lets go when it no longer binds. The best-climb speed is the floor
// because it is where an aeroplane climbs fastest: a height it cannot hold
// there it can hold at no speed, and slower is only nearer the stall.
//
// **What was tried first, and why not.** Holding the speed as soon as it fell
// near the least, with throttle still to give, held it in ordinary flight at
// the best-climb speed too: the throttle opened, a Cessna at 3,000 ft sped up
// to 82 knots and was 110 ft off its height. Holding it from 5 knots above
// the least chased the gusts in moderate turbulence, 80 knots in a 500 ft/min
// climb taken for a speed about to fail, and the climb held to nothing.
// Holding it from a knot above the least without the trend let an aeroplane
// slowing fast on little power through by 2.3 knots. And holding the speed
// without opening the throttle left the throttle and the elevator sharing it,
// the throttle at 0.8 and a Cherokee coming down 1,250 ft when it could have
// climbed.
//
// **The least is the best-climb speed, or 5 knots below a slower speed asked
// for.** A speed asked for below the best-climb speed is flown as asked - slow
// flight, an approach, a stall lesson's entry - and is a speed to hold, not a
// floor. So the least is 5 knots below it, or as far below it as the
// best-climb speed is above it where that is less, so that the least moves
// smoothly as the speed asked for passes the best-climb speed. The altitude
// hold still flies an aeroplane into the stall when it is asked for a speed
// below the stall, as a stall lesson enters one.
//
// **Only a light aeroplane's** (sim::Aircraft's `climb_floor_kts`). A light
// aeroplane's climb speed is its handbook's best rate of climb, Vy, the
// speed the whole rule stands on. The other classes' climb speeds are not
// that. The jets' - airliners, the business jet, fighters and the bomber - are
// the speeds their climb rates were measured at on the model, chosen, not
// found to be the best. The Mosquito's is the speed of one climb test at
// 10,400 ft in one supercharger gear, and the S.23's the speed of its sea-level
// climb at one boost. None is the speed below which no height can be held,
// and a jet is kept from slowing by its angle of attack and a minimum speed,
// which this autopilot does not model. So they have no floor - but they have
// its capture (below), at the speed asked.
//
// **Only clean: flaps up, and the gear up where it retracts.** The best-climb
// speed is published clean, and it is the aeroplane's best climb only so; with
// the flaps and gear down it is neither the best climb nor a floor worth
// diving for. A Learjet in the stall lesson, gear and flaps down at 20,000 ft
// and unable to make the 250 knots it held at full thrust, dived 235 ft to
// hold its clean best-climb speed of 240 before the lesson had begun. Asked
// for a speed it cannot make, a clean aeroplane settles at the speed it can,
// which is above its best-climb speed by construction - the floor binds only
// below it - so a speed out of reach is never a reason to dive.
//
// **A turn may spend 3 knots.** The bank limit below lets a turn at full
// throttle spend 3 knots of the aeroplane's energy and then banks no more than
// it can sustain; the altitude hold keeps the height, so what is spent is
// speed. With the floor at the best-climb speed that spend became height
// instead - a Cessna 182 near its ceiling lost 32 ft in a turn, against the
// 20 ft band the turn is held to - and the floor acted before the bank limit
// had found the bank to sustain. So while the wings are banked the least is 3
// knots lower, the bank limit's own allowance, and it stays lower until the
// speed is back at the least without it, so that rolling out does not dive
// to buy back what the turn spent. The two rules then agree: the bank limit
// keeps a turn within 3 knots, and the floor catches only what gets past it.
//
// **Nor does it wait for the throttle when the throttle cannot be there in
// time.** Asked from cruise into her best-rate climb, a light aeroplane's
// throttle is cut to idle for the slower speed, and opens again at a quarter
// of its travel a second only as the speed comes down to it - four seconds
// to its stop, while she slows two knots a second with the nose up for the
// climb. The floor waited for the stop, and every light aeroplane sank 4.9
// to 6.3 knots through her climb speed, the J-3 Cub from 47.8 to 42.6. So
// the floor also takes over while the speed, on its trend, would reach the
// least before the throttle could reach its stop: the throttle opens fully
// at once, and the climb she has is held - not wound down on how fast she
// is still slowing, which took a Cessna down 800 ft/min at 80 knots - until
// she is within its knot of the least or no longer slowing; from there the
// limit finds the climb that keeps the speed, as above. It is the speed
// capture of a flight level change - the speed on the climb while the power
// comes up - for the one transition this autopilot otherwise flies on the
// throttle alone. Now each is within 1.3 knots of her climb speed.
//
// **Every aeroplane has that capture, at the speed asked, though only a light
// aeroplane has the floor** (`capture_only`). Slowed from cruise into her
// climb every other aeroplane sank 2.0 to 4.5 knots past her climb speed -
// the F-22A from 300 to 215.5 against 220 - for the same reason: her throttle
// at idle, opening only as the speed came, too late for the climb's power,
// while the climb went on spending speed. Her climb speed is no floor (above),
// but the speed asked is the speed to capture: so for her the least is the
// speed asked, the hold engages only as the capture - when the throttle
// cannot be at its stop in time, never merely because it is there - and once
// she has the climb asked it lets go, as a light aeroplane's does. Each is now
// within 0.9 knots. A lead on the throttle alone, its speed error read ahead
// by her deceleration over half the time the throttle needs to come back to
// where it was, was tried first and not kept: every one of them sank further,
// the S.23 to 95.2 and the F-22A to 210.9, because the climb's power is more
// than the cruise's the throttle came back to, and the lead shrank as the
// throttle opened.
//
// This is the underspeed protection of Lambregts' total energy control
// (AIAA 83-2239), which short of speed gives the elevator to the speed and
// the throttle all it has - as a floor alone rather than the whole scheme,
// because everywhere else this autopilot holds height on the elevator and
// speed on the throttle, and nothing here changes that.
constexpr double hold_speed_within_kts = 1.0;
constexpr double turn_may_spend_kts = 3.0;
constexpr double clean_flaps_deg = 0.5;
constexpr double below_asked_kts = 5.0;
constexpr double speed_trend_s = 5.0;
constexpr double speed_trend_filter_s = 1.0;
constexpr double climb_limit_per_knot = 30.0;        // ft/min a second
constexpr double climb_limit_per_knot_moved = 500.0; // ft/min
// Slowing faster than this, a knot a second, the floor may take over before
// the throttle is at its stop (below); slowed into a climb from cruise a
// light aeroplane slows two.
constexpr double slowing_kts_per_s = 1.0;

// Flaps up, and gear up where it retracts: the configuration the best-climb
// speed is published in, and the only one it is a floor for.
// **Her flaps are a lever's** (Aircraft::flap_lever): an aeroplane whose flaps
// are her own, scheduled on her speed as the F-22A's are, has them out by 3
// degrees at 252 kt and 15 at 220, her climb speed, and is clean whatever
// they are - she has no other way to fly.
bool clean(const Aircraft& a) {
    if (a.flap_lever() && a.has_property("fcs/flap-pos-deg") &&
        a.property("fcs/flap-pos-deg") > clean_flaps_deg) {
        return false;
    }
    return !a.gear_retracts() || a.property("gear/gear-pos-norm") <= 0.0;
}

double degrees(double radians) {
    return radians * 180.0 / std::numbers::pi;
}

double toward(double from, double to, double most) {
    return from + std::clamp(to - from, -most, most);
}

} // namespace

Autopilot::Autopilot(const Aircraft& aircraft, const Controls& controls)
    : a_(aircraft), last_(controls), last_kts_(aircraft.property("velocities/vc-kts")) {
    // Holding what the aircraft is doing now.
    modes_.heading_deg = a_.property("attitude/psi-deg");
    modes_.altitude_ft = a_.property("position/h-sl-ft");
    modes_.airspeed_kts = a_.property("velocities/vc-kts");
    // Each loop set to give the controls the aircraft has.
    bank_command_deg_ = a_.property("attitude/phi-deg");
    {
        const double v = a_.property("velocities/vt-fps");
        last_energy_ft_ = a_.property("position/h-sl-ft") + v * v / (2.0 * g_fps2);
        turn_energy_ft_ = last_energy_ft_;
    }
    // **Engaging steps nothing, whatever attitude it is handed.** The loop
    // starts commanding the attitude the aeroplane has, even when that is
    // outside the envelope it is allowed to ask for, and walks into the
    // envelope at its own pitch rate over the frames after. Seeding it to
    // the clamped value instead left the first frame asking for a pitch it
    // could not have and the elevator jumped by the difference: 0.21 of its
    // travel at nineteen degrees nose up, 0.80 out of a diving turn, where a
    // pilot's hand moves 0.017 in a frame.
    //
    // The integrals below are only a starting guess - what was roughly
    // holding the aeroplane. They used to carry a term cancelling the law's
    // own damping so that the first step landed exactly on the handed
    // control, and **that cancellation broke whenever the damping term was
    // larger than the integral's own limit**: a Mosquito handed over skidding
    // in its landing roll seeded a rudder integral of 9, kept 1 of it, and
    // slammed the rudder to its stop - the full travel, in one frame. The
    // first step in `fly()` now measures what the laws actually give and
    // carries the difference as an offset instead, which cannot break.
    pitch_command_deg_ = a_.property("attitude/theta-deg");
    // The vertical speed loop's integral is seeded on the first step, from
    // the climb asked then (`seed_climb_`).
    pitch_integral_deg_ = pitch_command_deg_;
    elevator_trim_ = controls.elevator;
    rudder_integral_ = controls.rudder;
    steady_yaw_rate_degps_ = degrees(a_.property("velocities/r-rad_sec"));
    throttle_integral_ = controls.throttle;
    if (a_.mixture_lever()) {
        leaner_.emplace(a_, controls.mixture);
    }
}

std::array<double*, 31> Autopilot::carried_numbers() {
    return {&climb_limit_fpm_, &last_kts_, &kts_per_s_, &turn_allowance_kts_,
            &bank_command_deg_, &bank_integral_deg_, &sustained_bank_deg_, &turn_energy_ft_,
            &last_energy_ft_, &energy_fpm_, &pitch_command_deg_, &climb_speed_kts_,
            &speed_integral_deg_, &sink_integral_fpm_, &unload_s_, &alpha_trend_, &lift_trend_,
            &last_alpha_, &last_lift_, &most_lift_, &stall_alpha_deg_, &lift_config_,
            &elevator_trim_, &aileron_trim_, &rudder_integral_, &steady_yaw_rate_degps_,
            &throttle_integral_, &fade_, &aileron_offset_, &elevator_offset_, &rudder_offset_};
}

std::array<bool*, 11> Autopilot::carried_flags() {
    return {&seed_climb_, &holding_speed_, &early_hold_, &spent_, &nose_at_stop_,
            &was_on_speed_, &unloading_, &unload_released_, &past_the_peak_, &seen_to_stall_,
            &engaging_};
}

Autopilot::Carried Autopilot::carried() const {
    Autopilot copy(*this);
    Carried out;
    const auto numbers = copy.carried_numbers();
    for (std::size_t i = 0; i < numbers.size(); ++i) out.numbers[i] = *numbers[i];
    const auto flags = copy.carried_flags();
    for (std::size_t i = 0; i < flags.size(); ++i) out.flags[i] = *flags[i];
    return out;
}

void Autopilot::carry(const Carried& carried) {
    const auto numbers = carried_numbers();
    for (std::size_t i = 0; i < numbers.size(); ++i) *numbers[i] = carried.numbers[i];
    const auto flags = carried_flags();
    for (std::size_t i = 0; i < flags.size(); ++i) *flags[i] = carried.flags[i];
}

void Autopilot::capture() {
    capture_ft_ = height_flown_to_ft();
}

std::optional<double> Autopilot::height_flown_to_ft() const {
    if (!modes_.altitude_ft) {
        return std::nullopt;
    }
    double h = *modes_.altitude_ft;
    if (floor_ft_) {
        h = std::max(h, *floor_ft_);
    }
    if (ceiling_ft_) {
        h = std::min(h, *ceiling_ft_);
    }
    return h;
}

Controls Autopilot::fly() {
    Controls c = last_;

    // Altitude, to the vertical speed wanted.
    const double climb_fpm = a_.property("velocities/h-dot-fps") * 60.0;
    double climb_wanted = modes_.vertical_speed_fpm;
    if (const std::optional<double> to_ft = height_flown_to_ft()) {
        const double rate = std::abs(modes_.vertical_speed_fpm);
        // The capture is let go once the height flown to is another.
        if (capture_ft_ && *capture_ft_ != *to_ft) {
            capture_ft_.reset();
        }
        const double per_foot = capture_ft_ ? capture_fpm_per_foot : fpm_per_foot;
        climb_wanted = std::clamp(per_foot * (*to_ft - a_.property("position/h-sl-ft")),
                                  -rate, rate);
    } else {
        // A vertical speed held, no further than the limits: at either, held
        // there as a height would be.
        const double h = a_.property("position/h-sl-ft");
        const double rate = std::max(std::abs(modes_.vertical_speed_fpm), 700.0);
        if (ceiling_ft_) {
            climb_wanted = std::min(climb_wanted,
                                    std::clamp(fpm_per_foot * (*ceiling_ft_ - h), -rate, rate));
        }
        if (floor_ft_) {
            climb_wanted = std::max(climb_wanted,
                                    std::clamp(fpm_per_foot * (*floor_ft_ - h), -rate, rate));
        }
    }

    // **A climb she was handed steeper than the one asked comes down to it
    // at `ease_climb_fpm_per_s`** (ease_climb), not in a step.
    if (eased_climb_fpm_) {
        if (climb_wanted >= *eased_climb_fpm_) {
            eased_climb_fpm_.reset();
        } else {
            eased_climb_fpm_ =
                std::max(climb_wanted, *eased_climb_fpm_ - ease_climb_fpm_per_s * dt);
            climb_wanted = *eased_climb_fpm_;
        }
    }

    // **The vertical speed loop starts from the pitch she has, whatever
    // climb is asked first**: its integral is her pitch less the
    // proportional part of the climb asked over the climb she has, so its
    // first command is her pitch. It was her pitch plus that part of the
    // climb she had, which is the same only for a climb asked of none - an
    // autopilot engaged holding its height, as it is in a stall or a
    // descent, where nothing changes. Asked for any other climb first, the
    // nose was stepped by the proportional part of it: a light aeroplane
    // handed from her take-off at 1,025 ft/min, eased (below) from that
    // climb, was pitched 4 degrees up, and the 172P sagged 3.2 kt.
    //
    // **And within the pitch envelope**: the integral is the pitch her
    // steady climb wants, and no climb wants a pitch the envelope refuses.
    // Taken over diving, the proportional part of the climb she was short
    // of put it far below the envelope's floor - an F-35B handed over at
    // 8,000 ft/min down was seeded 45 degrees nose-down - and as the dive
    // eased the pitch wanted fell with it, the command walking back down
    // and the integral, not wound while the command walked, never catching
    // up: she pulled out in shallow swings, and from a ten-second dive into
    // the ground (PROJECT_STATUS.md, 2026-10-14). The command still starts
    // from her pitch and walks at the pitch rate, so nothing steps. And
    // taken over climbing past the top, the same the other way: seeded 41
    // degrees nose-up, an F-15C handed over at 20 degrees held her nose at
    // the top while the climb went, and was 2,041 ft above her height. The
    // top is 15 in every mode here: the stall entry's higher one
    // (hold_height_to_the_stall) is engaged level, never in such a climb.
    //
    // **Asked for less climb than she has, it is the pitch that climb
    // wants** - climbing faster than asked, level above the height held, or
    // level with a descent asked: the angle of attack she has, times the
    // cosine of her bank, plus the flight path of the climb asked through
    // the air (asin of it over her true airspeed) - the attitude she would
    // fly the climb asked at. The pitch-to-path relation is the speed law's
    // own (below: the pitch less the angle of attack is the path, wings
    // level), with the bank's cosine for a banked wing. **From the air, not
    // from her climb over the ground**: taken as her pitch less the path of
    // her inertial climb, a hand-over in an updraft took the updraft for a
    // climb - the speed-hold test's turbulence reads 834 ft/min up at its
    // first step whatever the aircraft, and the C172P, level, was seeded at
    // -4.45 degrees, her pitch less a 4.3-degree gust angle.
    // Seeded as above instead, it is her pitch plus the proportional part of
    // the climb she must lose, a pitch for more climb than she has, not less:
    // the B-2A, handed over by her climb-out at lift-off 20 ft past 500 ft
    // and climbing 3,800 ft/min, was seeded at the top of the envelope, 15
    // degrees, for a level flight that wants 2; the command walked down, and
    // as her climb came off the integral, not wound while it walked, raised
    // her nose again to 9 degrees, and she climbed a second time, to 838 ft.
    // The command still walks from her pitch. **Its cost**: handed over
    // level and asked to descend - to a height 1,000 ft below or at 1,000
    // ft/min - it pushes her over harder than the old seed, and the nose
    // comes back up briefly past where she was handed over within ten
    // seconds as the descent settles (docs/status, 2026-12-02, has the
    // figures).
    // **Asked for more, it is seeded as above**: the same sign error, but
    // measured, it never asked the nose the wrong way - the C172P, 737-300
    // and F-15C handed over diving at 2,000 and at 6,000 ft/min and asked
    // to hold their height: its floor, -10 degrees, holds the integral
    // where the pitch wanted from it is up, and it winds up at 0.002
    // degrees a second for each ft/min short.
    if (seed_climb_) {
        seed_climb_ = false;
        const double speed_fps = std::max(a_.property("velocities/vt-fps"), 1.0);
        const auto path_deg = [&](double fpm) {
            return degrees(std::asin(std::clamp(fpm / 60.0 / speed_fps, -1.0, 1.0)));
        };
        pitch_integral_deg_ = std::clamp(
            climb_fpm > climb_wanted
                ? a_.property("aero/alpha-deg") *
                          std::cos(a_.property("attitude/phi-deg") * std::numbers::pi / 180.0) +
                      path_deg(climb_wanted)
                : pitch_command_deg_ - pitch_per_fpm * (climb_wanted - climb_fpm),
            least_pitch_deg, most_pitch_deg);
    }

    // The airspeed and its trend, kept current whatever the modes and the
    // configuration, so that nothing jumps when either changes.
    const double kts = a_.property("velocities/vc-kts");
    const double moved_kts = kts - last_kts_;
    last_kts_ = kts;
    kts_per_s_ += (moved_kts / dt - kts_per_s_) * dt / speed_trend_filter_s;

    // **The angle of attack the wing stalls at, as this aeroplane has flown
    // it**: the angle at the greatest lift coefficient seen since the flaps
    // or the gear last moved. Nothing tells the autopilot where a model's
    // lift peaks, so it watches: an aeroplane that has flown past its peak
    // has shown it, and one that has not has shown only angles it flew
    // without stalling. The stall recovery keeps the wing below it.
    {
        const double config = (a_.has_property("fcs/flap-pos-deg")
                                   ? a_.property("fcs/flap-pos-deg")
                                   : 0.0) +
                              10.0 * a_.property("gear/gear-pos-norm");
        const double alpha = a_.property("aero/alpha-deg");
        const double lift = a_.property("forces/fwz-aero-lbs") /
                            std::max(a_.property("aero/qbar-psf") *
                                         a_.property("metrics/Sw-sqft"),
                                     1.0);
        if (std::abs(config - lift_config_) > configuration_moved) {
            lift_config_ = config;
            most_lift_ = lift;
            stall_alpha_deg_ = alpha;
        } else if (lift > most_lift_) {
            most_lift_ = lift;
            stall_alpha_deg_ = alpha;
        }
        // **Seen to stall**: past that angle with the angle rising and the
        // lift falling, both on their trends over a quarter of a second -
        // the lift actually going over its peak, not an angle past one a
        // gust or a pull once set. Until the wing is back under the angle.
        alpha_trend_ += ((alpha - last_alpha_) / dt - alpha_trend_) * dt / stall_trend_s;
        lift_trend_ += ((lift - last_lift_) / dt - lift_trend_) * dt / stall_trend_s;
        last_alpha_ = alpha;
        last_lift_ = lift;
        if (alpha <= stall_alpha_deg_) {
            seen_to_stall_ = false;
        } else if (alpha > stall_alpha_deg_ + past_the_peak_deg && alpha_trend_ > 0.0 &&
                   lift_trend_ < 0.0) {
            seen_to_stall_ = true;
        }
    }

    // Held back, when the speed is short, to what keeps the airspeed at the
    // least it may fly at.
    const double climb_asked = climb_wanted;
    const std::optional<double> floor_kts = a_.climb_floor_kts();
    const bool capture_only = !floor_kts;
    if (floor_kts || modes_.airspeed_kts) {
        const double speed_now_fps = a_.property("velocities/vt-fps");
        if (!clean(a_)) {
            // **No floor with the flaps or the gear out, and none held over.**
            // A hold left standing would pin the throttle at its stop.
            holding_speed_ = false;
            turn_allowance_kts_ = 0.0;
        } else {
            // **In gusts or turbulence the floor is half the gust factor
            // higher** (sim::in_gusts), as the climb asked is: up to the
            // fastest she may hold, where one is given.
            double least_kts = capture_only
                                   ? *modes_.airspeed_kts
                                   : in_gusts(*floor_kts, a_.gust_factor_kt(), fastest_kts_);
            if (!capture_only && modes_.airspeed_kts && *modes_.airspeed_kts < least_kts) {
                least_kts = *modes_.airspeed_kts -
                            std::min(least_kts - *modes_.airspeed_kts, below_asked_kts);
            }
            // A turn may spend its allowance of speed (see the bank limit
            // below), and has it until the speed is back.
            if (std::abs(bank_command_deg_) >= banked_deg) {
                turn_allowance_kts_ = turn_may_spend_kts;
            } else if (kts >= least_kts) {
                turn_allowance_kts_ = 0.0;
            }
            least_kts -= turn_allowance_kts_;
            const double over_kts = kts - least_kts;
            // **Or the throttle cannot be at its stop in time**: slowing
            // towards the least, the speed would be there before the
            // throttle, at `throttle_rate`, could open fully - a light
            // aeroplane asked into her best-rate climb from cruise, which
            // wants all her power, with her throttle cut for the slower
            // speed (`early_hold_`, below). Only while she is slowing by
            // more than `slowing_kts_per_s`: level at her best-climb speed,
            // a wobble's tenths of a knot a second engaged it, opened the
            // throttle, and a Cessna at 3,000 ft held her height only to
            // 17 ft, and 23 in a turn.
            const bool too_late =
                modes_.airspeed_kts && kts_per_s_ < -slowing_kts_per_s && over_kts > 0.0 &&
                (throttle_stop - last_.throttle) / throttle_rate >= over_kts / -kts_per_s_;
            const bool at_stop =
                !capture_only && (!modes_.airspeed_kts || last_.throttle >= throttle_stop);
            if (!holding_speed_ && (at_stop || too_late) &&
                over_kts + speed_trend_s * std::min(kts_per_s_, 0.0) <
                    hold_speed_within_kts) {
                holding_speed_ = true;
                early_hold_ = !at_stop;
                early_holds_ += early_hold_ ? 1 : 0;
                climb_limit_fpm_ = std::min(climb_fpm, climb_wanted);
            } else if (holding_speed_) {
                // **Engaged early, the climb she has is held while the
                // throttle opens**, until the speed is within the hold's
                // knot of the least, or no longer slowing: from there the
                // limit finds the climb that keeps it, and lets go once she
                // has the climb asked. Wound from the start, on how fast she was
                // still slowing, it took her down 800 ft/min at 80 kt.
                early_hold_ =
                    early_hold_ && over_kts > hold_speed_within_kts && kts_per_s_ < 0.0;
                if (!early_hold_) {
                    climb_limit_fpm_ += climb_limit_per_knot * over_kts * dt +
                                        climb_limit_per_knot_moved * moved_kts;
                }
            }
            if (holding_speed_) {
                // **Bounded, so it cannot wind up**: no more than the climb
                // asked for, and no steeper than the descent the pitch
                // envelope's least pitch gives at this speed - past that the
                // pitch cannot follow it. Not the vertical speed the altitude
                // hold captures heights at: short of power the descent that
                // keeps the speed is steeper than that, and bounded there a
                // Cherokee on a fifth of its throttle slowed to 63 knots.
                // **Where it is a capture alone, it holds back a climb and
                // never asks for a descent**: level, descending or gliding
                // the elevator is not what spends her speed, and no floor
                // says she must keep it. Let down to a descent, the F-22A
                // gliding round her tightest orbit stalled, and the 747-400
                // and F-35B entering an orbit level from a faster speed
                // strayed 74 ft from their height.
                const double steepest_fpm =
                    capture_only ? 0.0
                                 : -speed_now_fps * 60.0 *
                                       std::sin(-least_pitch_deg * std::numbers::pi / 180.0);
                climb_limit_fpm_ = std::clamp(climb_limit_fpm_, steepest_fpm,
                                              std::max(climb_wanted, steepest_fpm));
                if (climb_limit_fpm_ >= climb_wanted) {
                    holding_speed_ = false;
                } else {
                    climb_wanted = climb_limit_fpm_;
                }
            }
        }
    }

    // The aeroplane's energy, as the height it would have with its true
    // airspeed climbed away, and its rate, smoothed over a second.
    const double speed_fps = a_.property("velocities/vt-fps");
    const double energy_ft =
        a_.property("position/h-sl-ft") + speed_fps * speed_fps / (2.0 * g_fps2);
    energy_fpm_ += ((energy_ft - last_energy_ft_) / dt * 60.0 - energy_fpm_) * dt /
                   energy_filter_s;
    last_energy_ft_ = energy_ft;

    // Heading, through bank, to aileron.
    const double phi = a_.property("attitude/phi-deg");
    const bool upset = std::abs(phi) > upset_bank_deg;
    const double p = degrees(a_.property("velocities/p-rad_sec"));
    if (std::abs(bank_command_deg_) < banked_deg) {
        turn_energy_ft_ = energy_ft;
        spent_ = false;
    } else {
        // A descent asked for is energy the turn is not spending.
        turn_energy_ft_ += std::min(climb_asked, 0.0) / 60.0 * dt;
    }
    const double above_ft =
        energy_ft - (turn_energy_ft_ - speed_fps * turn_may_spend_fps / g_fps2);
    if (last_.throttle < throttle_stop || std::abs(bank_command_deg_) < banked_deg) {
        sustained_bank_deg_ =
            toward(sustained_bank_deg_, most_bank_deg, bank_rate_degps * dt);
    } else {
        spent_ = spent_ || above_ft <= 0.0;
        if (spent_) {
            sustained_bank_deg_ = std::clamp(
                sustained_bank_deg_ +
                    (bank_per_energy_ft * above_ft + bank_per_energy_fpm * energy_fpm_) * dt,
                least_sustained_bank_deg, most_bank_deg);
        }
    }
    double bank_wanted = 0.0;
    const std::optional<double> heading_deg = away_deg_ ? away_deg_ : modes_.heading_deg;
    if (!away_deg_ && modes_.bank_deg && !modes_.heading_deg) {
        // A bank asked for, and no heading: flown, with none of the
        // heading's integral.
        bank_integral_deg_ = 0.0;
        bank_wanted = std::clamp(*modes_.bank_deg, -sustained_bank_deg_, sustained_bank_deg_);
    } else if (heading_deg) {
        const double off = std::remainder(*heading_deg - a_.property("attitude/psi-deg"), 360.0);
        if (std::abs(off) < bank_integral_within_deg) {
            bank_integral_deg_ =
                std::clamp(bank_integral_deg_ + bank_integral_per_degree * off * dt,
                           -most_bank_integral_deg, most_bank_integral_deg);
        }
        bank_wanted = std::clamp(bank_per_degree_off * off + bank_integral_deg_,
                                 -sustained_bank_deg_, sustained_bank_deg_);
    }
    // In an upset, wings level first, and briskly: no turn is asked until
    // they are, and the bank asked comes back at the upset's roll rate.
    if (upset) {
        bank_wanted = 0.0;
    }
    const double bank_command_was_deg = bank_command_deg_;
    bank_command_deg_ = toward(bank_command_deg_, bank_wanted,
                               (upset ? upset_roll_rate_degps : bank_rate_degps) * dt);
    // **The bank it is asked for, not one near it**: an integral finds the
    // aileron the bank needs held. Proportional alone, it settled where the
    // aileron's error balanced the aeroplane's own roll: a Cessna 182 asked
    // for 25 degrees banked 30 to the left and 25 to the right, and near its
    // ceiling the extra bank's drag cost it the height.
    // **At any bank turned at** - banked_deg or more asked, not in an upset -
    // once the bank commanded has caught up with the bank wanted, no longer
    // walking towards it at the roll rate. Rolling in, the bank lags the
    // command by design, and an integral wound up on that lag overbanked
    // every turn by 4 degrees, and the 747, 787 and A380 to 29.6 to 29.8
    // (every_aircraft_turns_ninety_degrees_without_overbanking_or_overshooting).
    // **And not wound further against the aileron's stop**: with the aileron
    // already at full travel the way the error asks, more trim buys nothing
    // and would have to unwind after. It worked only at the bank limit until
    // 2026-10-13, and below it every bank asked was held short: asked for 15,
    // the Cherokee at 74 kt was 4.2 short, the Mosquito, the S.23 and the 182
    // up to 3 (every_aircraft_asked_for_a_steady_bank_of_15_or_25_degrees_holds_it_within_a_degree),
    // and a navigator's arc, flown by a bank asked, was flown wide.
    // **And only while the bank asked is not falling towards level**, faster
    // than steady_bank_degps: rolling out onto a heading, the bank asked falls
    // away by several degrees a second, the bank lags it, and an integral
    // wound up on that lag turned the Mosquito 4.29 degrees past her heading,
    // against the 3.45 she turned with it at the bank limit alone and the 4
    // the test allows. Swept (2026-10-13), the gate at 0.25, 0.5 and 1 degree
    // a second turned her 3.70, 3.78 and 3.95 past, and strayed the Cherokee
    // 0.066, 0.063 and 0.063 of her radius off a fly-by turn: 0.5 is the
    // middle, clear of both bounds, and is what the orbit, lesson and landing
    // tests were run against. Held to a bank moving either way under it, not
    // only falling, the loiter law's arc, whose bank asked moves as it
    // corrects, lost the integral, and the Cherokee strayed 0.092.
    // **Wings level it is gone at once**: below banked_deg asked, or in an
    // upset, it falls to nothing within aileron_trim_level_s, so no trim a
    // turn found is left on the aileron as the wings come level - near the
    // ground, after a turn onto final, a held trim is a wing going down.
    // Left on wings level, it chased turbulence (a climb in moderate
    // turbulence settled in 38 s against 30) and a stall's wing drop (a
    // flying boat not recovered from its stall). Banked but not found -
    // rolling, or the bank falling - it fades out at the rate it was found.
    const double bank_error_deg = bank_command_deg_ - phi;
    const bool at_stop =
        std::abs(last_.aileron) >= 0.999 && bank_error_deg * last_.aileron > 0.0;
    const bool steady =
        std::abs(bank_command_deg_) - std::abs(bank_command_was_deg) > -steady_bank_degps * dt;
    if (!upset && !at_stop && steady && std::abs(bank_command_deg_) >= banked_deg &&
        std::abs(bank_wanted - bank_command_deg_) < 0.01) {
        aileron_trim_ = std::clamp(
            aileron_trim_ + aileron_trim_per_degree * (bank_command_deg_ - phi) * dt,
            -most_aileron_trim, most_aileron_trim);
    } else if (upset || std::abs(bank_command_deg_) < banked_deg) {
        aileron_trim_ = toward(aileron_trim_, 0.0, most_aileron_trim / aileron_trim_level_s * dt);
    } else {
        aileron_trim_ = toward(aileron_trim_, 0.0, most_aileron_trim / 10.0 * dt);
    }
    c.aileron = aileron_per_degree * (bank_command_deg_ - phi) - aileron_per_degps * p +
                aileron_trim_;

    // The ball, to rudder.
    const double beta = a_.property("aero/beta-deg");
    rudder_integral_ =
        std::clamp(rudder_integral_ - a_.rudder_integral_rate() * beta * dt, -1.0, 1.0);
    // And the yaw damper: the yaw rate, its steady part washed out.
    const double r_degps = degrees(a_.property("velocities/r-rad_sec"));
    steady_yaw_rate_degps_ += (r_degps - steady_yaw_rate_degps_) * dt / yaw_washout_s;
    c.rudder = -rudder_per_degree * beta + rudder_integral_ +
               a_.yaw_damper_per_degps() * (r_degps - steady_yaw_rate_degps_);

    // Vertical speed, through pitch, to elevator.
    const double climb_off = climb_wanted - climb_fpm;
    // **The envelope bounds what is asked for, not where the loop starts.**
    // Clamping the command itself would snap an aeroplane handed over
    // outside the envelope straight to its edge in one frame, which is a
    // jolt; clamping the target lets the command walk there at the pitch
    // rate, which is the autopilot taking over rather than grabbing.
    const bool on_speed = modes_.speed_on_elevator && modes_.airspeed_kts.has_value();
    // **Entering a stall, the envelope's top bounds the flight path, not the
    // nose** (AutopilotModes::hold_height_to_the_stall): the nose may rise
    // above it by the angle of attack the wing has - **until the wing has
    // gone past the angle its lift peaked at**, by three tenths of a degree,
    // and from then until the mode is let go the top is the nose's again.
    // The entry is to the stall, not into it: held level past the peak, a
    // 737-300 left thirty seconds was flown into a stall she was never
    // recovered from, and an F-35B and a Short S.23 pulled 2.9 g getting out.
    // Let go a degree past it, the A320 left thirty seconds pulled 2.13 g,
    // two degrees 2.22; three tenths, 1.90. **And never more than 5 degrees
    // above the nose**: a wing whose lift is flat at its peak, as the
    // 172P's, mushes without ever going past it by three tenths, and asked
    // for the flight path's top the pitch command wound up to 30 degrees
    // with her nose at 7 - and the recovery, engaged from that command,
    // zoomed her up past 20 degrees of pitch. A nose that follows, as a
    // fighter's does, is not held back by it.
    if (!modes_.hold_height_to_the_stall) {
        past_the_peak_ = false;
    } else if (a_.property("aero/alpha-deg") > stall_alpha_deg_ + past_the_peak_deg) {
        past_the_peak_ = true;
    }
    const double top_deg =
        modes_.hold_height_to_the_stall && !past_the_peak_
            ? std::max(most_pitch_deg,
                       std::min(most_pitch_deg + std::max(a_.property("aero/alpha-deg"), 0.0),
                                a_.property("attitude/theta-deg") + above_the_nose_deg))
            : most_pitch_deg;
    if (on_speed) {
        const double short_kts = *modes_.airspeed_kts - kts;
        // The flight path as the wing sees it: the pitch less the angle of
        // attack, which is the path itself with the wings level.
        const double theta_deg = a_.property("attitude/theta-deg");
        const double alpha_deg = a_.property("aero/alpha-deg");
        const double path_deg = theta_deg - alpha_deg;
        const bool stalled = alpha_deg >= stall_alpha_deg_;
        // Seen going over its lift's peak (`seen_to_stall_`), not only at
        // the greatest angle seen yet, which a wing slowing towards its stall
        // is on every step.
        const bool past_its_peak_now =
            seen_to_stall_ && alpha_deg > stall_alpha_deg_ + past_the_peak_deg;
        if (stalled) {
            pitch_command_deg_ = std::min(pitch_command_deg_, theta_deg);
        }
        if (!was_on_speed_) {
            // Engaged from the pitch commanded now, which is the pitch that
            // was holding the aeroplane: short of the speed, the law asks for
            // less at once, and the command walks there at the pitch rate.
            speed_integral_deg_ = pitch_command_deg_;
            sink_integral_fpm_ = 0.0;
        }
        // Short of the speed and gaining it slower than it should, more sink
        // is asked, as long as that lasts; at the speed, none.
        sink_integral_fpm_ =
            short_kts > 0.0
                ? std::max(sink_integral_fpm_ +
                               sink_per_slow_gain * (least_gain_kts_per_s - kts_per_s_) * dt,
                           0.0)
                : 0.0;
        // **The wing is kept below the angle it stalled at**: the pitch may
        // be no more than the pitch now less the angle of attack past that
        // angle. A speed alone does not
        // unload a wing: an A320 diving out of a stall at 156 knots, past
        // the speed it was asked for, was held at 27 degrees of alpha with
        // the elevator full up, still stalled and sinking 10,000 ft/min.
        const double wing_limit_deg = theta_deg - (alpha_deg - stall_alpha_deg_);
        // The angle the wing is held below: a tenth under its stall, and
        // under the angle that pulls the pull-out's load at this speed.
        const double qs = std::max(a_.property("aero/qbar-psf") * a_.property("metrics/Sw-sqft"),
                                   1.0);
        const double lift_now = a_.property("forces/fwz-aero-lbs") / qs;
        const double lift_at_most_g = pull_out_most_g * a_.property("inertia/weight-lbs") / qs;
        const double lift_per_degree =
            std::max(most_lift_, 0.1) / std::max(stall_alpha_deg_, 1.0);
        const double held_below_deg =
            std::min(stall_alpha_deg_ * (1.0 - stall_alpha_kept_below),
                     alpha_deg + (lift_at_most_g - lift_now) / lift_per_degree);
        const double held_limit_deg = theta_deg - (alpha_deg - held_below_deg);
        // The floor is lowered only while the aeroplane is short of its
        // speed or its wing is stalled - while it is recovering; otherwise
        // the envelope is the one every mode keeps.
        const double floor_deg =
            short_kts > 0.0 || stalled
                ? std::max(std::min({least_pitch_deg, path_deg, wing_limit_deg}),
                           steepest_unload_deg)
                : least_pitch_deg;
        const double sink_off_fpm =
            -sink_per_knot_short_fpm * std::max(short_kts, 0.0) - sink_integral_fpm_ - climb_fpm;
        const double pitch_law = speed_integral_deg_ + pitch_per_fpm * sink_off_fpm;
        double pitch_wanted = std::clamp(std::min(pitch_law, held_limit_deg), floor_deg,
                                         most_pitch_deg);
        // **The pull-out is gentle**: the nose comes up no faster than any
        // mode raises it, and not at all past the load the aeroplane is
        // allowed with its flaps down - it waits there for the speed.
        const double load_g = a_.property("accelerations/Nz");
        if (load_g >= pull_out_most_g) {
            pitch_wanted =
                std::max(std::min({pitch_wanted, pitch_command_deg_,
                                   theta_deg - pitch_per_g_over * (load_g - pull_out_most_g)}),
                         steepest_unload_deg);
        }
        const double down_rate_degps =
            short_kts > 0.0 || stalled ? unload_rate_degps : pitch_rate_degps;
        double pitch_next = std::clamp(pitch_wanted, pitch_command_deg_ - down_rate_degps * dt,
                                       pitch_command_deg_ + pitch_rate_degps * dt);
        // Rolled past the upset's bank, here too the nose is not raised -
        // an approach, a glide or a stall recovery as much as a cruise: a
        // pull while banked past 45 degrees tightens the turn, not the
        // descent, and a stall recovery with a wing down unloads first.
        if (upset) {
            pitch_next = std::min(pitch_next, pitch_command_deg_);
        }
        // **The integral winds only while the law's pitch is the pitch
        // given**: not while the command is still walking there, and not
        // while the law asks for more than the envelope allows at either end,
        // where winding would leave it to unwind before the nose could move.
        if (pitch_next == pitch_wanted && pitch_law == pitch_wanted) {
            speed_integral_deg_ += pitch_integral_per_fpm * sink_off_fpm * dt;
        }
        pitch_command_deg_ = pitch_next;
        // The vertical speed loop follows, so that letting go of the speed
        // takes the pitch on from where it is.
        pitch_integral_deg_ = pitch_command_deg_ - pitch_per_fpm * climb_off;
        // **Unloading the stalled wing before the power comes, but not for
        // ever** (the throttle, below): the hold is let go on the first of
        // `most_unload_s` since it began, the ground nearer than
        // `least_unload_agl_ft`, or the nose at its floor with the angle of
        // attack not falling - a wing the elevator cannot unload, which
        // only the power and the speed it brings will.
        if (!past_its_peak_now) {
            unloading_ = false;
            unload_released_ = false;
            unload_s_ = 0.0;
        } else {
            unload_s_ += dt;
            longest_unload_s_ = std::max(longest_unload_s_, unload_s_);
            const bool too_long = unload_s_ >= most_unload_s;
            const bool too_low = a_.property("position/h-agl-ft") < least_unload_agl_ft;
            const bool stuck = pitch_command_deg_ <= floor_deg + 1e-9 && alpha_trend_ >= 0.0;
            if (!unload_released_ && (too_long || too_low || stuck)) {
                unload_released_ = true;
                ++unload_releases_;
            }
            unloading_ = !unload_released_;
        }
    } else {
        unloading_ = false;
        unload_released_ = false;
        unload_s_ = 0.0;
        const double pitch_wanted = std::clamp(
            pitch_integral_deg_ + pitch_per_fpm * climb_off, least_pitch_deg, top_deg);
        double pitch_next = toward(pitch_command_deg_, pitch_wanted, pitch_rate_degps * dt);
        // **Rolled past the upset's bank, the wings come level before the
        // nose comes up** (sim/autopilot.hpp): the nose is not raised.
        if (upset) {
            pitch_next = std::min(pitch_next, pitch_command_deg_);
        }
        // The integral winds only while the pitch asked for is the pitch given.
        if (pitch_next == pitch_wanted) {
            pitch_integral_deg_ += pitch_integral_per_fpm * climb_off * dt;
        }
        pitch_command_deg_ = pitch_next;
    }
    // **The nose at its highest and the climb still short**: the pitch can
    // give no more of the climb, so the speed must - see the throttle.
    nose_at_stop_ = !on_speed && pitch_command_deg_ >= top_deg &&
                    climb_off > nose_at_stop_short_fpm;
    was_on_speed_ = on_speed;
    const double theta_off = pitch_command_deg_ - a_.property("attitude/theta-deg");
    const double q = degrees(a_.property("velocities/q-rad_sec"));
    // **Nor is it wound nose-up while the wing is past the angle its lift
    // peaked at** - a pitch a stalled wing cannot have, as an upset's is.
    // Holding the height into a stall, the integral wound the trim to its
    // nose-up stop, and the stall recovery inherited it: an A320 left thirty
    // seconds in her stall was handed over with the elevator +0.9 nose-up
    // and kept it there through a dive to 168 kt, pulling 1.95 g as her wing
    // came back through its peak; the Mosquito 2.22. With it, 1.81 and 1.71.
    //
    // **Only once the wing has been seen to stall** (`seen_to_stall_`): the
    // angle past the peak, rising, with the lift falling. Read off the angle
    // alone, a peak learnt low - a gust's or a pull's - would have refused
    // the trim in ordinary slow flight later.
    const bool past_its_peak = seen_to_stall_ &&
                               a_.property("aero/alpha-deg") > stall_alpha_deg_ + past_the_peak_deg;
    if (past_its_peak && theta_off > 0.0) {
        ++trim_held_steps_;
    }
    if (!upset && !(past_its_peak && theta_off > 0.0)) {
        elevator_trim_ = std::clamp(elevator_trim_ + trim_rate * theta_off * dt, -1.0, 1.0);
    }
    c.elevator =
        elevator_trim_ + elevator_per_degree * theta_off - elevator_per_degps * q;

    // **What the laws differ from the controls they were handed, on the very
    // first step, is an offset that fades over two seconds.** `last_` still
    // holds those handed controls here, because it is only replaced at the
    // end of this function. Measuring the offset rather than deriving it is
    // what makes it exact: there is no term to get wrong, and no limit for it
    // to fall foul of. The throttle is not in this - its law is already rate
    // limited from `last_.throttle`, so it cannot step.
    if (engaging_) {
        engaging_ = false;
        aileron_offset_ = last_.aileron - c.aileron;
        elevator_offset_ = last_.elevator - c.elevator;
        rudder_offset_ = last_.rudder - c.rudder;
    }
    c.aileron = std::clamp(c.aileron + aileron_offset_ * fade_, -1.0, 1.0);
    c.elevator = std::clamp(c.elevator + elevator_offset_ * fade_, -1.0, 1.0);
    c.rudder = std::clamp(c.rudder + rudder_offset_ * fade_, -1.0, 1.0);
    fade_ *= std::exp(-dt / offset_fade_s);
    c.aileron = toward(last_.aileron, c.aileron, a_hands_pace);
    c.elevator = toward(last_.elevator, c.elevator, a_hands_pace);
    c.rudder = toward(last_.rudder, c.rudder, a_hands_pace);

    // **The recovery takes the flaps up to a go-around's**, where the
    // aeroplane's figures give one (Aircraft::go_around_flaps), at a hand's
    // pace, and never lowers them. A Cherokee at full power and full rich at
    // 4,700 ft with her 40 degrees of landing flap, at the stall lesson's
    // recovery speed, sinks 190 ft/min for as long as she is flown, so she is
    // never level and never recovered; her handbooks climb out at 25 degrees
    // (assets/figures/pa28.xml). An aeroplane whose figures give
    // none keeps the flaps it was handed, as every one did before.
    if (on_speed) {
        if (const std::optional<double> go_around = a_.go_around_flaps()) {
            c.flaps = toward(last_.flaps, std::min(last_.flaps, *go_around), a_hands_pace);
        }
    }

    // Airspeed, to throttle.
    if (modes_.airspeed_kts) {
        // **With the nose at its highest and the climb short, the speed
        // asked for rises**, a knot a second up to `most_climb_speed_kts`
        // over it, while she holds it: the throttle opens to the faster
        // speed, and the wing climbs on less incidence. It falls back as
        // fast once the nose comes down or the climb comes. Only from the
        // speed asked, not on the way down to it: a stall demonstrated by
        // asking for ten knots under the stall is still a stall.
        // **And never past the fastest it may hold** (`limit_speed`): with
        // none given it is not raised at all.
        const double may_raise_kts =
            fastest_kts_ ? std::clamp(*fastest_kts_ - *modes_.airspeed_kts, 0.0,
                                      most_climb_speed_kts)
                         : 0.0;
        const double held_kts = *modes_.airspeed_kts + climb_speed_kts_;
        if (nose_at_stop_ && std::abs(held_kts - kts) < 5.0) {
            climb_speed_kts_ = std::min(climb_speed_kts_ + dt, may_raise_kts);
        } else {
            climb_speed_kts_ = std::max(climb_speed_kts_ - dt, 0.0);
        }
        climb_speed_kts_ = std::min(climb_speed_kts_, may_raise_kts);
        const double speed_off =
            *modes_.airspeed_kts + climb_speed_kts_ - a_.property("velocities/vc-kts");
        // **Short of speed for the height asked, the throttle opens.** While
        // the climb is held back for the speed, the aeroplane wants all the
        // power it has, whatever the airspeed loop makes of a speed that is
        // where it was asked to be; the integral follows, so letting go of
        // the speed takes the throttle on from where it is.
        // **Not while the wing is still stalled, though**: the recovery
        // unloads the wing first and opens the throttle after, as the FAA
        // teaches (Airplane Flying Handbook, FAA-H-8083-3C, chapter 5: reduce
        // the angle of attack, then add power), and the throttle is held
        // where it is until the wing, seen to stall, is back below the angle
        // its lift peaked at (`unloading_`). The
        // propellers' slipstream lifts the wing behind them: a Mosquito left
        // thirty seconds in her stall at 5,000 ft, given full power as her
        // nose went down, pulled 1.88 g coming back through her lift's peak
        // at 123 knots; given it once the wing was unstalled, 1.69.
        //
        // The climb short of what is asked, as the knots it would buy in
        // `climb_as_speed_s` (above): a climb in excess is speed the
        // throttle is not to chase.
        // Not where the speed floor is the rule for that trade - a light
        // aeroplane, clean - which is Lambregts' own underspeed rule (above).
        const double climb_as_kts =
            a_.climb_floor_kts() && clean(a_)
                ? 0.0
                : std::clamp(climb_as_speed_s * g_fps2 * (climb_off / 60.0) /
                                 std::max(speed_fps, 1.0) / fps_per_kt,
                             -most_climb_as_kts, most_climb_as_kts);
        const double lag_s = a_.throttle_lag_s();
        const double lead_kts = lag_s > 0.0 ? lag_s * kts_per_s_ : 0.0;
        const double led_kts = speed_off + climb_as_kts - lead_kts;
        const double wanted =
            unloading_                   ? last_.throttle
            : holding_speed_ || on_speed ? 1.0
                                         : throttle_integral_ + throttle_per_knot * led_kts;

        const double next =
            std::clamp(toward(last_.throttle, wanted, throttle_rate * dt), 0.0, 1.0);
        if (holding_speed_ || on_speed) {
            throttle_integral_ = next;
        } else if (std::abs(wanted - next) <= throttle_integral_behind &&
                   !((next <= 0.0 && wanted < 0.0) || (next >= 1.0 && wanted > 1.0))) {
            throttle_integral_ += throttle_integral_per_knot * speed_off * dt;
        }
        c.throttle = next;
    }

    if (leaner_) {
        c.mixture = leaner_->lean(c.throttle);
    }

    last_ = c;
    return c;
}

} // namespace glideslope::sim
