#!/usr/bin/env python3
"""make_learjet35a.py - glideslope's Gates Learjet 35A, written from published data.

JSBSim has no Learjet. This script writes one: the airframe from its FAA-
approved flight manual and type certificate; its aerodynamics from NASA's
measurements of its forebear, the Learjet 23 - a full-scale wind tunnel
test and a flight identification - and Gates Learjet's own drag analysis of
the Learjet 25; and its engines from JSBSim's Tay 620 made a TFE731-2. Its
figures are its flight manual's, in assets/figures/learjet35a.xml.

    python3 tools/make_learjet35a.py           write the files
    python3 tools/make_learjet35a.py --check   exit 1 if what is committed differs

Where each number comes from:

  Gates Learjet 35A/36A Airplane Flight Manual, FM-108, change 23 (the AFM)
    The model's frame is the AFM's: fuselage stations, butt and water lines,
    in inches. The mean aerodynamic chord, 82.75 in, its leading edge at
    station 362.17 (figure 3, WB-4, and A10CE); the gear, the nose wheel at
    station 153.63 and the mains at 396.83, their axles at water lines -17.98
    and -16.72 at rest (WB-4); the fuel: 357 gallons in the tip tanks at
    station 385.6, 374 in the wings at 385.8 and 200 in the fuselage at 440.2
    (WB-17 and A10CE), at 6.7 lb a gallon; the flaps' settings, 8 and 20
    degrees for take-off and 40 for landing (5-1); the yaw damper (1-14B);
    and the horizontal stabilizer's take-off setting for the centre of
    gravity, 7.6 degrees nose up at 5% of the chord to 7.2 at 20% and 5.0 at
    28% and aft (figure 2-2, TAKEOFF TRIM - CG FUNCTION), in degrees of the
    stabilizer's leading edge down from its rigging neutral, as the
    maintenance manual's take-off limits (below) are.
    Its stall speeds (figure 5-11) set the lift's maximum at each flap
    setting, which the figures then fly.
  Learjet 35/35A/36/36A Maintenance Manual, 27-40-00, Adjustment/Test (Feb
  11/00): the horizontal stabilizer's rigging
    Its travel, on the 35-067 and after and those modified by AAK 76-4: the
    nose-down stop 1 deg 30' to 1 deg 55' leading edge down from its rigging
    neutral, and the nose-up stop 8 deg 30' to 9 deg 00' leading edge down;
    the model's stops are the middles of those tolerances, 1.71 and 8.75
    degrees. Its figure 202 puts the take-off limits on the same scale, 4 deg
    39' to 7 deg 54', which is the AFM's figure 2-2.
  FAA type certificate data sheet A10CE, revision 67
    The TFE731-2-2B's take-off thrust, 3,500 lb; the controls' travel:
    elevator 16 degrees up and 15 down, ailerons 18 each way, rudder 30,
    spoilers 40.
  NTSB, WPR22FA068 (Learjet 35A N880Z), operational factors factual report
    That 35A's basic empty weight, 10,173 lb, which the AFM leaves for each
    aircraft's records; and its figure 2, the span between the tip tanks'
    centres, 38 ft 1 in.
  NASA TN D-6573, Soderman and Aiken, Full-Scale Wind-Tunnel Tests of a
  Small Unpowered Jet Aircraft with a T-Tail (1971) - a Learjet 23
    The wing's planform - its area 0.9655 of its span times its mean chord,
    which with the 35A's span and chord makes the 35A's area, 253.5 sq ft,
    which no 35A document gives; the flaps' lift, 0.015 a degree at 20 and
    0.013 at 38; the full spoiler's 80% more drag; and, per radian, the
    lateral and directional derivatives it measured: the rolling moment of
    sideslip, -0.097 at no incidence to -0.149 at 14 degrees, and the yawing
    moment, 0.143 to 0.166 (figure 30); each aileron's rolling moment, 0.080
    (figure 25); the rudder's yawing moment, -0.0745 (figure 27).
  and, from its figure 7 - the same elevator settings at tail incidences of
    0.4 and -7 degrees, flaps up - the stabilizer's pitching moment, 0.0368 a
    degree, 2.11 a radian: the pitching moment at no incidence goes from 0.051
    to 0.323 as the stabilizer goes from 0.4 to -7.
  NASA TN D-7647, Wingrove's identification of a Lear Jet's longitudinal
  coefficients from flight (1974), table II
    The lift slope, 5.12; the lift and pitching moment at no incidence, 0.111
    and 0.066; the pitching moments of incidence, -0.810, elevator, -1.036,
    and pitch rate, -16.46; the elevator's lift, 0.342.
  Ross and Neal, of Gates Learjet, Learjet Model 25 Drag Analysis, in the
  NASA/Industry/University General Aviation Drag Reduction Workshop (1975),
  figure 6
    The drag at zero lift, 0.0210 at Mach 0.60, and the drag due to lift: the
    induced drag with a span efficiency of 1, and the profile drag's rise with
    lift, which together make one of 0.906.
  USAF C-21A fact sheet
    Mach 0.81, 461 knots, at 41,000 ft.

  Learjet 35/35A/36/36A Maintenance Manual, 6-00-00, figure 1 sheet 2
    The side view, by which the ventral fin's lower aft edge - what her tail
    strikes the runway with, pivoting on the main wheels - is placed (below,
    TAIL_AFT_IN); the model had nothing behind its main wheels to strike.
  The same manual, 6-00-02 figure 1 (Fuselage Structural Station Diagram)
  and 6-00-03 figure 1 (Major Structural Member Locations)
    Her keel, which she rests on with her wheels up: the fuselage's bottom at
    WL 0 from frame 9 to frame 15, FS 221.59 to 355.49, the keel beam under
    the wing at WL 0 from FS 346.63, and her nose and keel aft measured off
    the diagram (below, KEEL).
  The same figure, both sheets, as the NTSB's docket for DCA00MA005 prints
  it (Airworthiness 13, attachment 2, Configuration Drawings, Learjet Model
  35), and MM 6-00-01's fuselage diameter, 5 ft 3 in
    The heights of the nacelles, the tip tanks and the wing above the
    fuselage's bottom, WL 0, and the nacelles' butt line (below, "Heights").
  Raymer's class I mass groups, as Scholz's Aircraft Design lecture notes
  (HAW Hamburg, chapter 10, table 10.2) tabulate them
    The weights by which the empty aircraft's centre of gravity's height is
    estimated from those heights (below, EMPTY_CG_WL).

Estimated, as no source gives them, each named below with its number: the
empty aircraft's centre of gravity - its height from the drawings and
Raymer's mass groups - its inertias, the stations of the engines and the
payload's place, the damping in roll and yaw and the side force, the
engines' thrust with height and speed, the drag rise's Mach, the gear's
springs and the wheels' size, the fan's, for a stopped engine's drag, and
where the stabilizer's rigging neutral lies on the flight model's scale.

**The alpha-rate terms on the dynamic pressure without its sideways part**
(tools/alpha_rate.py, JSBSim issue #89): braked to a stop in a crosswind, her
angle of attack is undefined, its rate swings, and multiplied by the whole
dynamic pressure it pitched her by tens of degrees a second.

**Her pitch terms keyed to the angle of attack on the dynamic pressure without
its sideways part** (alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-15):
Cmalpha. Standing or slowing in a crosswind her angle of attack, atan2(w, u),
is any angle at all - about 91 degrees standing on her brakes in 15 kt across -
and on the whole dynamic pressure, which counts the crosswind, it pitched her
nose down by 1,710 ft-lb; on aero/qbarUW-psf, nothing; the air's whole moment
on her is 85 ft-lb. Her wing is swept, about 13 degrees at the quarter chord,
where issue #89 did not look; simple sweep theory (NACA Report 863;
alpha_rate.py's docstring) puts the part of a beam wind's moment that goes with
the angle of attack near nothing standing, as qbarUW does, where on qbar it is
as large as the undefined angle makes it. Standing, qbarUW is the nearer; in
flight, at a few degrees of sideslip, the two differ by its cosine squared, and
the theory's pressure lies between them, under 1% from either (alpha_rate.py).

**Her lift keyed to the angle of attack on the same dynamic pressure**
(alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-15): CLalpha, with her flaps'
columns in it. Standing on her brakes in 15 kt straight across, her angle of
attack, atan2(w, u), was -36 to 100 degrees, and on the whole dynamic pressure,
which counts the crosswind, the term lifted her by up to 300 lb either way; on
aero/qbarUW-psf, nothing. JSBSim issue #89's guidance, written into the
FlightGear wiki's "JSBSim Aerodynamics": QBarUW "is more appropriate for CL
than the generic QBar" - a wing's lift is made by the air in the plane of u and
w. Her wing is swept, about 13 degrees at the quarter chord: the sweep argument
above (simple sweep theory, NACA Report 863) holds for the lift of the same
wing as for its moment - standing, qbarUW is the nearer; in flight, at a few
degrees of sideslip, the two are under 1% apart. Her lift terms not keyed to
the angle of attack (CLq, CLde, CLstab and CLspoilers) were not this change's:
they are moved below (2026-10-23).

**Her wing's drag keyed to the angle of attack on the same dynamic pressure**
(alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-16): CD0, her drag against the
angle of attack. Standing on her brakes in 15 kt straight across, her angle of
attack, atan2(w, u), was -52 to 99 degrees, and on the whole dynamic pressure,
which counts the crosswind, it drew her along the beam wind by up to 310 lb; on
aero/qbarUW-psf, nothing. The same reasoning as her lift's, above: a wing's
drag at its angle of attack is made by the air in the plane of u and w, and the
sideways part runs along its span - the drag that rolled the J-3 Cub onto her
wing standing in a beam wind (make_j3cub.py). In flight, at a few degrees of
sideslip, the two differ by its cosine squared. Her wing is swept: moved on the
same argument as her lift, simple sweep theory
(alpha_rate.with_alpha_terms_on_qbar_uw).

**Her alpha limits** (2026-10-23): the angles of attack JSBSim's trim searches,
which without them are -5 to 20 degrees - past every flap setting's stall,
where her lift falls, so that the trim saw no lift enough at either end and
failed even where she flies, clean at the plan's slowest (140 kt at 16,411 lb).
They are -5 degrees to the greatest angle any setting of her flaps reaches
before it stalls (lift_table's peaks, from the AFM's stall speeds); nothing
else in the model reads them.

**Her own loading inside her flight manual's limits** (2026-10-24): what a
player given no loading flies. Until then her model carried no one, and full
tanks: 16,411 lb at FS 392.0, 36.1% of her chord, aft of the AFM's 30% limit
(section 1, Weight and C.G. Limits; assets/figures/learjet35a.xml, cg_limits),
because her empty centre of gravity is estimated at 32% (EMPTY_CG) and her
fuselage tank sits at FS 440.2, 94% of her chord. Now a crew of two, 400 lb,
as her figures' light loading carries (OWN_PAYLOAD_LBS), and her wing and tip
tanks full with the fuselage tank empty (OWN_FUSELAGE_LBS): 15,471 lb at FS
385.4, 28.1%, inside her forward limit there, 14.1%, and her aft. With the
fuselage tank full as well she would lie at 33.4%, still aft of it.

**Her lift terms not keyed to the angle of attack on the dynamic pressure
without its sideways part** (alpha_rate.with_unkeyed_terms_on_qbar_uw,
2026-10-23, with_alpha_terms_on_qbar_uw for a lift with pitch rate whose
coefficient the angle picks): CLde, CLstab, CLspoilers and CLq. On the whole
dynamic pressure they counted the crosswind standing. Standing on her brakes
with her engines stopped in 15 kt straight across, a lifting control set one at
a time, they lifted her by up to 29 lb (speedbrake out); now under 0.1 lb at
every setting (the standing test in tests/unit/test_departure.cpp). JSBSim
issue #89's guidance puts the whole of CL on QBarUW; alpha_rate.py says why,
for swept surfaces too. In flight, at a few degrees of sideslip, the two differ
by its cosine squared.

**Her pitching moments not keyed to the angle of attack on the dynamic pressure
without its sideways part** (alpha_rate.with_unkeyed_terms_on_qbar_uw,
2026-10-28): Cm0, Cmq, Cmde, Cmstab and Cmflaps. On the whole dynamic pressure
they counted the crosswind standing, as her lift did. Standing on her brakes
with her engines stopped in 15 kt straight across, a control set one at a time,
they pitched her by up to 475 ft-lb (stick back); now by 0.01 ft-lb at most (the
standing test in tests/unit/test_departure.cpp). The FlightGear wiki's guidance
from JSBSim issue #89 puts Cm on QBarUW; alpha_rate.py says why, for swept
surfaces too. In flight, at a few degrees of sideslip, the two differ by its
cosine squared.

**Her side force out of her plane of symmetry standing in a beam wind**
(side_force.with_side_force_tapered, 2026-10-29). JSBSim makes it along its
wind axes' y, which at 90 degrees of sideslip lies in her plane of symmetry at
an undefined angle of attack: standing in 15 kt across, it pushed her fore and
aft or up and down and pitched her about her centre of gravity. Every side
term (CYb and her rudder's, ailerons', roll and yaw rates') is now tapered by
cos^2 beta: kept whole at small sideslip, 0.992 at 5 degrees and 0.933 to
0.883 at a crosswind slip's 15 to 20 (a little easier to hold, within what a
linear slope knows there, her fin stalling), none broadside, where her drag
with sideslip pushes her. The taper is chosen, not a crossflow's share.
Spins and departures are not examined. side_force.py says why.

**Every airframe contact damped for the mass it moves** (2026-12-01): her
outputs pass through ground.airframe_damped(), which damps each airframe
contact critically, for its own spring, for the mass a push there moves -
her empty mass, less what rolling and pitching her gives way by - in place
of a damping sized for all of her. Her worst c dt / m_eff was 3.76 at her nose keel;
past 2 the 120 Hz step reverses the point's speed instead of taking it off,
and leaned on a tip an aeroplane was thrown off it. Every contact is now
under 2 (ctest: every_models_contacts_are_damped_within_what_a_120_hz_step_holds).
"""

import math
import sys

import alpha_rate
import side_force
import airliner
import fighter
import ground
import written
from airliner import OUT, PINNED

SCRIPT = "make_learjet35a"
MODEL = "learjet35a"
ENGINE = "TFE731-2"

# The wing: the span between the tip tanks' centres, the mean aerodynamic
# chord and its leading edge (inches), and the area its planform makes.
SPAN_FT = 38.0 + 1.0 / 12.0
MAC_IN = 82.75
LEMAC = 362.17
AREA = 0.9655 * SPAN_FT * MAC_IN / 12.0
ASPECT = SPAN_FT ** 2 / AREA


def mac(fraction):
    return LEMAC + fraction * MAC_IN


# Weights: the NTSB's basic empty weight, its centre of gravity estimated at
# 32% of the chord - the AFM warns it may be aft of the flight limit, 30%;
# the payload in the cabin, at station 300, its middle.
EMPTY_LBS = 10173.0
EMPTY_CG = 0.32
PAYLOAD_STATION = 300.0
# Inertias: the radii of gyration of Calspan's Learjet 25 model (AFIT thesis
# ADA424733, table 1 - the one published, if of low confidence), roll's
# scaled by the 35A's span over the 25's, TN D-6573's 34.1 ft, and yaw as the
# root of roll's and pitch's squares, as the 25's is to within 4%.
RADII_25_FT = (6.90, 7.39)
# The fuel, at 6.7 lb a gallon.
TIP_LBS = 357.0 / 2.0 * 6.7
WING_LBS = 374.0 / 2.0 * 6.7
FUSELAGE_LBS = 200.0 * 6.7
# Her own loading, what a player given no loading flies: a crew of two, as her
# figures' light loading, and her wing and tip tanks full, the fuselage tank
# empty - inside her flight manual's limits (docstring, "Her own loading").
OWN_PAYLOAD_LBS = 400.0
OWN_FUSELAGE_LBS = 0.0

# The engines: TFE731-2, 3,500 lb; their thrust with speed and height
# (fighter.thrust_lapse) - Mattingly's form, set to fly the cruise figure.
THRUST_LB = 3500.0
LAPSE_EXPONENT = 0.0
LAPSE_THROTTLE_RATIO = 1.0
LAPSE_FALL = 3.8
ENGINE_STATION = 470.0
# The nacelles' centreline, measured off MM 6-00-00 figure 1 (below,
# "Heights"): BL 47.5 and WL 48.
ENGINE_BUTT = 47.5
ENGINE_WATER = 48.0
FAN_IN = 27.3

# **Heights, from her drawings.** The model's frame is the AFM's, whose WL 0
# is the bottom of the fuselage (MM 6-00-02 figure 1, frames 9 to 15), and
# the fuselage's constant section is 63 in across outside (MM 6-00-01,
# "Outside diameter 5 ft 3 in"): its centreline is WL 31.5. The rest is
# measured off MM 6-00-00 figure 1 sheet 2 - the front and side views, as the
# NTSB's copy prints them (DCA00MA005, Airworthiness 13, attachment 2), at
# 200 dpi - each view scaled by its own published dimensions: the front view
# by its 8 ft 3 in tread (1.54 px/in), which puts its fuselage 63.0 in
# across, as the text says; the side view by its 48 ft 7 in length and 20 ft
# 2 in wheelbase (1.56 and 1.55 px/in), which put its fuselage 62.5 in deep.
# Each height is taken from the fuselage, not from the drawn ground: the
# drawn main wheel is 13 in across and its axle 14.7 in under the fuselage,
# where the tyre is 17.5 in and the AFM's axle WL -16.72, so the drawn ground
# is some 4.5 in high - which is also why the drawing's 12 ft 3 in height
# reads 2 to 4 in short. The model's ground stays the AFM's axles' and the
# tyres'.
#   - The nacelles' centreline: in the front view 17.2 in above the
#     fuselage's centre and 47.6 in out from it; in the side view 15 in below
#     the fuselage's top, 48 in above its bottom. WL 48, BL 47.5. MM 6-00-03's
#     engine beams, which carry the pylons, are at WL 40, below it.
#   - The tip tanks: 24 in across, their centres 12.5 in below the fuselage's
#     centre in the front view - WL 19, their bottoms WL 7.
#   - The wing, at the fuselage's side, WL 14.5 at the middle of its depth;
#     its tip, at the tip tank's centre, WL 19; its fuel taken at WL 16.
TIP_TANK_WL = 19.0
TIP_TANK_RADIUS_IN = 12.0
WING_TANK_WL = 16.0
# The fuselage tank, at FS 440.2 aft of the baggage compartment, below the
# engine beams: estimated in the fuselage's lower half, WL 20.
FUSELAGE_TANK_WL = 20.0
# The payload: seated on the cabin's floorboards, WL 5.87 (MM 6-00-02), a
# seated person's weight some 20 in above them - estimated, WL 26.
PAYLOAD_WL = 26.0
# **The empty aircraft's centre of gravity's height - an estimate, as no
# document prints it**, made the way a designer makes it before one is
# weighed: each mass group's weight by Raymer's class I factors for
# transports (Raymer, Aircraft Design: A Conceptual Approach, 1989, as
# tabulated by Scholz, Aircraft Design lecture notes, HAW Hamburg, chapter
# 10, table 10.2), at its height from the drawings above. At her maximum
# take-off weight, 8,301 kg:
#   wing, 49 kg/m2 of 19.15 m2 exposed (253.3 sq ft less 63 in by the 108 in
#     root chord inside the fuselage), 938 kg at WL 16.5 (root 14.5, tip 19);
#   fuselage, 24 kg/m2 of some 54 m2 wetted, 1,296 kg at WL 31.5;
#   horizontal tail, 27 kg/m2 of 5.02 m2, 136 kg at WL 120, atop the fin;
#   vertical tail, 27 kg/m2 of 3.56 m2, 96 kg at WL 85 (its spars WL 55 to
#     95, MM 6-00-02 figure 5);
#   nose and main gear, 0.006 and 0.037 of the take-off mass, 50 kg at WL -8
#     and 307 kg at WL -5, extended (axles WL -18 and -17, the AFM's);
#   power plant, 1.3 times two 329 kg TFE731-2s, 855 kg at WL 48;
#   systems and items, 0.17 of the take-off mass, 1,411 kg at WL 25 - under
#     the fuselage's centreline: floorboards WL 5.87, baggage floor 24.8.
# The transport column, not the general-aviation one, because she is
# certificated as a transport (14 CFR part 25) and its sum is within 10% of
# her empty weight, where the general-aviation column's, 2,909 kg, is 37%
# short; that column puts the whole at WL 29.8, 0.7 in lower.
# 5,090 kg in all against her 4,614 empty, and WL 30.5: the fuselage's
# centreline, near enough, as a low-wing aeroplane's with its engines on its
# fuselage is. Its uncertainty is mostly the systems': at WL 18 or at the
# centreline the whole is WL 28.5 or 32.3.
EMPTY_CG_WL = 30.5

# The lift: at no incidence and its slope (TN D-7647); the flaps' lift by
# TN D-6573's per-degree effectiveness; and each setting's greatest, from the
# AFM's stall speeds at 18,300 lb - 130, 116.5, 112 and 105.5 knots.
ZERO_ALPHA_LIFT = 0.111
LIFT_SLOPE = 5.12
FLAP_DEGREES = [0, 8, 20, 40]
FLAP_LIFT = [0.0, 0.015 * 8, 0.015 * 20, 0.013 * 40]
MAX_LIFT = [1.262, 1.571, 1.700, 1.916]
# The drag: at zero lift, the 25's; the span efficiency; the flaps', gear's and
# drag rise's, set here.
ZERO_LIFT_DRAG = 0.0210
SPAN_EFFICIENCY = 0.906
FLAP_DRAG = [0.0, 0.010, 0.030, 0.080]
GEAR_DRAG = 0.020
DRAG_DIVERGENCE = 0.77
# Pitch: TN D-7647's, per radian; the pitching moment of the flaps set here.
CL_DE, CL_Q = 0.342, 7.0     # the lift of pitch rate: the tunnel's tail's
CM_ZERO, CM_ALPHA, CM_DE, CM_Q, CM_ADOT = 0.066, -0.810, -1.036, -16.46, -5.0
FLAP_PITCH = -0.03           # at 40 degrees
# **The trimmable horizontal stabilizer.** The pitch trim moves it, not the
# elevator: the 35A trims by its stabilizer, and is set for take-off by it
# (the AFM's figure 2-2). Its pitching moment a radian (TN D-6573 figure 7),
# its lift by the elevator's ratio of lift to moment - the same tail at the
# same arm - and its travel, the maintenance manual's. Its rate is estimated:
# its whole travel in sixteen seconds, near half a degree a second.
#
# **Why it is here.** With the pitch trim on the elevator, and no take-off
# setting, the elevator alone had to lift the nose wheel, and could not until
# 132 knots with the stick fully back - its rotation speed is 125 - so she
# left the runway at 152 by the book, and pulled early no sooner. Set as the
# AFM sets it, on the manual's travel (below), she leaves at 128.8 by the
# book and 124.1 pulled early from 91 knots: the nose wheel comes off at
# about 113 with the stick fully back, and she cannot be rotated early (a
# tail; the moment budget is in docs/PROJECT_STATUS.md). The heights from her
# drawings (below) changed that little: raised to WL 48, the thrust's
# nose-down moment about the main wheels grew by about as much as raising
# the centre of gravity to WL 30.5 grew the acceleration's nose-up one, and
# the nose wheel came off 1.5 knots sooner than at WL 22 and WL 0.
CM_STAB = -2.11
CL_STAB = CL_DE * CM_STAB / CM_DE
STAB_TRAVEL_S = 16.0
# **The rigging's neutral on the flight model's scale - estimated, and why
# no source fixes it.** The manual measures the stabilizer with the aircraft
# levelled (MM 8-10-00, by plumb bob) and a clinometer on a contour board on
# the stabilizer (27-40-00): its neutral is level with the aircraft's own.
# The flight model's zero is TN D-6573's tail incidence of nought - its
# pitching moment there, 0.051 + 0.0368 x 0.4 = 0.066, is TN D-7647's - and
# that report gives the Learjet 23's own travel, 0.4 to -7.0 degrees, as an
# incidence without saying from what; TN D-7647 gives no stabilizer settings
# at all (its flights' pitching moment at no incidence is one constant for
# whatever trim they flew at). Taken as the same zero, the 35A could not be
# trimmed in the cruise: she needs 1.81 degrees nose down of the model's zero
# (350 knots at 10,000 ft, her light loading, aftmost at 28.8% of the chord),
# and her stop is 1.71 nose up of it - and the AFM's take-off settings would
# be 2.3 to 3.3 degrees nose up of her trim at V2. So the 23's pitching moment
# does not carry to the 35A on one reference, and nothing published corrects
# it: TN D-7647's wind-tunnel values (table II), the one other source,
# have the pitching moment of incidence larger, -1.12 a radian against the
# flight's -0.81, and the elevator's -1.34 against -1.036 - a stabilizer
# scaled alike would be weaker - and either spreads her trims wider.
#
# **What one offset can and cannot fit**, measured with the travel unbounded
# (each loading her figures name, flaps 40 at 1.3 times its stall, flaps 8 at
# V2, 1.2 times its stall):
#   - the cruise, 250 to 350 knots up to Mach 0.81: the offset at least 3.52;
#   - the approach at its reference speed (most nose up, 5.08, the landing
#     loading at 125 knots): at most 8.75 - 5.08 = 3.67;
#   - the AFM's take-off setting as her trim at V2 with the gear down: 2.25 to
#     3.29 by loading (forward to aft), or 3.45 to 4.13 at V2 and ten with it
#     up. No one offset does this at every loading - the model's trim moves
#     with the centre of gravity a degree more across the chart than the
#     AFM's setting does - and at V2 none of them reaches the cruise's 3.52.
# The offset here, 3.6, is within the cruise's and the approach's bounds; it
# favours the cruise over the take-off, whose setting is then 0.3 to 1.4
# degrees nose down of her trim at V2, and she cannot be rotated early (a
# tail). The take-off anchor is not used because at any offset it gives she
# cannot be trimmed in the cruise.
STAB_ZERO_DEG = 3.6
STAB_NOSE_DOWN_STOP_DEG, STAB_NOSE_UP_STOP_DEG = 1.71, 8.75  # leading edge down, rigged
STAB_NOSE_DOWN_DEG = STAB_ZERO_DEG - STAB_NOSE_DOWN_STOP_DEG   # on the model's scale
STAB_NOSE_UP_DEG = STAB_NOSE_UP_STOP_DEG - STAB_ZERO_DEG
# The AFM's figure 2-2: the take-off setting, degrees leading edge down from
# the rigging's neutral, by the centre of gravity's place along the chord.
TAKEOFF_TRIM = [(0.05, 7.6), (0.20, 7.2), (0.28, 5.0), (0.30, 5.0)]
# Lateral: TN D-6573's; the damping and side force estimated (see above).
CL_BETA = [(0.0, -0.097), (0.14, -0.120), (0.244, -0.149)]
CN_BETA = [(0.0, 0.143), (0.14, 0.143), (0.244, 0.166)]
CL_DA = 0.080                # a side's, per radian of it
CN_DR = -0.0745
CY_BETA, CY_DR, CL_DR = -0.76, 0.14, 0.020
CL_P, CL_R, CN_P, CN_R = -0.50, 0.10, -0.03, -0.18
YAW_DAMPER_GAIN = 1.0
BRAKING_FRICTION = "0.50"
# **What her tail strikes with: the ventral fin's lower aft edge**, measured
# off MM 6-00-00's side view (Aircraft Dimensions, figure 1 sheet 2), scaled
# by its own dimensions - 48 ft 7 in overall and 20 ft 2 in between the
# wheels, which agree to 0.3% (2.187 and 2.180 pixels an inch at 200 dpi).
# Of the airframe's lower outline behind the main wheels, the point the
# least angle reaches from where the main wheel meets the ground is on the
# ventral fin, 199.4 in aft of it and 47.3 in above (13.4 degrees, standing
# at rest as drawn); the fin's whole lower edge is within half a degree of
# it. The drawing's 12 ft 3 in height reads 3% short on the same scale, so
# the height is good to about 1.5 in, a third of a degree. On the model's
# struts, extended as they are when she rotates, she strikes at 14.0.
# **Measured from the drawn wheel, not the fuselage**, unlike the heights
# above: from the fuselage's bottom the fin's edge is WL 27.6 (the NTSB's
# copy, 42 px over 1.53 px/in), 6 in higher than here, because the drawn
# ground is some 4.5 in high of the AFM's axles and tyres. Which to believe
# the drawing does not settle - its 12 ft 3 in height reads 2 in short from
# its drawn ground and 3 in over from the AFM's - so the angle the airframe
# allows is 14.0 to 15.6 degrees, and the lower, the drawing's as drawn, is
# kept.
TAIL_AFT_IN, TAIL_UP_IN = 199.4, 47.3

# **What she rests on with her wheels up: her keel**, at the frames her
# structural station diagram names (MM 6-00-02 figure 1 sheet 1, Fuselage
# Structural Station Diagram, the intaerotechamt copy; FS 0 is her nose, and
# her nose's skin is at FS 86.75). Its sheet 2 puts the fuselage's bottom at
# WL 0 "typical frame 9 to frame 15" - FS 221.59 and 355.49 - and MM 6-00-03
# figure 1 her keel beam under the wing at WL 0 at its forward end, FS
# 346.63. Before them, her nose ahead of its wheel well, and behind them the
# keel under the wing are measured off the same diagram at 300 dpi, its
# stations scaled from her nose to her aft pressure bulkhead, FS 421.42 (4.385
# px/in), and its heights by the fuselage's 63 in (4.277 px/in) from the
# WL 0 drawn at frames 9 and 15: frame 1, FS 107.38, WL 4.5; frame 22, FS
# 411.85, WL 2.2 - the keel rising from about FS 360 to the bulkhead. Her
# centre of gravity's limits, FS 366.31 to 387.00 (the AFM's, in
# assets/figures/learjet35a.xml), lie between frames 15 and 22, so she rests
# on them nearly level and on one tip tank, 7 in above her belly; frames 1
# and 9 keep her off her nose. The model had none: on
# her tip tanks and ventral fin alone, her centre of gravity ahead of them,
# she tipped on to her nose and over on to her back. Each takes
# tools/ground.py's scraping friction and stiffness.
KEEL = (("NOSE_KEEL", 107.38, 4.5), ("FRAME_9_KEEL", 221.59, 0.0),
        ("FRAME_15_KEEL", 355.49, 0.0), ("FRAME_22_KEEL", 411.85, 2.2))


def metrics():
    return ("    <metrics>\n"
            f"        <wingarea unit=\"FT2\"> {AREA:.1f} </wingarea>\n"
            f"        <wingspan unit=\"FT\"> {SPAN_FT:.2f} </wingspan>\n"
            f"        <chord unit=\"FT\"> {MAC_IN / 12.0:.3f} </chord>\n"
            + written.location(mac(0.25), 0.0, EMPTY_CG_WL, "        ", "AERORP")
            + written.location(150.0, -12.0, 30.0, "        ", "EYEPOINT")
            + written.location(86.75, 0.0, 0.0, "        ", "VRP") +
            "    </metrics>\n")


def mass_balance():
    slugs = EMPTY_LBS / 32.174
    kx = RADII_25_FT[0] * SPAN_FT / 34.1
    ky = RADII_25_FT[1]
    kz = math.hypot(kx, ky)
    ixx, iyy, izz = (slugs * k * k for k in (kx, ky, kz))
    return ("    <mass_balance>\n"
            f"        <ixx unit=\"SLUG*FT2\"> {ixx:.0f} </ixx>\n"
            f"        <iyy unit=\"SLUG*FT2\"> {iyy:.0f} </iyy>\n"
            f"        <izz unit=\"SLUG*FT2\"> {izz:.0f} </izz>\n"
            f"        <ixz unit=\"SLUG*FT2\"> {0.05 * izz:.0f} </ixz>\n"
            f"        <emptywt unit=\"LBS\"> {EMPTY_LBS:.0f} </emptywt>\n"
            + written.location(mac(EMPTY_CG), 0.0, EMPTY_CG_WL, "        ", "CG") +
            "        <pointmass name=\"Payload\">\n"
            f"            <weight unit=\"LBS\"> {OWN_PAYLOAD_LBS:.0f} </weight>\n"
            + written.location(PAYLOAD_STATION, 0.0, PAYLOAD_WL, "            ") +
            "        </pointmass>\n"
            "    </mass_balance>\n")


def ground_reactions():
    # The wheels' contact 9 in below their axles, and 2.5 in lower with the
    # struts extended; the springs compressing that under the weight each
    # carries at 18,300 lb, and damped near critical; the nose wheel steering
    # 5 degrees with the pedals, as JSBSim's airliners' does.
    weight = 18300.0
    nose_share = (396.83 - mac(0.24)) / (396.83 - 153.63)
    out = "    <ground_reactions>\n"
    out += written.bogey("NOSE", 153.63, 0.0, -17.98 - 9.0 - 2.5, nose_share * weight / 0.21,
                         nose_share * weight / 0.8, 5, "NONE", "0.80")
    for side, sign in (("LEFT", -1.0), ("RIGHT", 1.0)):
        out += written.bogey(f"{side}_MAIN", 396.83, sign * 49.5, -16.72 - 9.0 - 2.5,
                             (1.0 - nose_share) / 2.0 * weight / 0.21, (1.0 - nose_share) / 2.0 * weight / 0.8,
                             0, side, BRAKING_FRICTION)
    for name, y in (("LEFT_TIP_TANK", -SPAN_FT * 6.0), ("RIGHT_TIP_TANK", SPAN_FT * 6.0)):
        out += written.structure(name, 385.6, y, TIP_TANK_WL - TIP_TANK_RADIUS_IN, weight, weight / 5.0)
    # The ventral fin, what her tail strikes the runway with (MM 6-00-00,
    # figure 1 sheet 2; the docstring says how it was measured).
    out += written.structure("VENTRAL_FIN", 396.83 + TAIL_AFT_IN, 0.0,
                             -16.72 - 9.0 + TAIL_UP_IN, weight, weight / 5.0)
    # Her keel, what she rests on with her wheels up (KEEL, above).
    out += ground.contact_elements([(name, x, 0.0, z) for name, x, z in KEEL], weight)
    return out + "    </ground_reactions>\n"


def propulsion():
    out = "    <propulsion>\n"
    for y in (-ENGINE_BUTT, ENGINE_BUTT):
        out += (f"        <engine file=\"{ENGINE}\">\n"
                + "".join(f"            <feed>{t}</feed>\n" for t in range(5)) +
                "            <thruster file=\"direct\">\n"
                + written.location(ENGINE_STATION, y, ENGINE_WATER, "                ") +
                "            </thruster>\n"
                "        </engine>\n")
    tanks = [(-SPAN_FT * 6.0, 385.6, TIP_TANK_WL, TIP_LBS), (SPAN_FT * 6.0, 385.6, TIP_TANK_WL, TIP_LBS),
             (-90.0, 385.8, WING_TANK_WL, WING_LBS), (90.0, 385.8, WING_TANK_WL, WING_LBS),
             (0.0, 440.2, FUSELAGE_TANK_WL, FUSELAGE_LBS)]
    for y, x, z, lbs in tanks:
        contents = OWN_FUSELAGE_LBS if lbs == FUSELAGE_LBS else lbs
        out += ("        <tank type=\"FUEL\">\n"
                + written.location(x, y, z, "            ") +
                f"            <capacity unit=\"LBS\"> {lbs:.0f} </capacity>\n"
                f"            <contents unit=\"LBS\"> {contents:.0f} </contents>\n"
                "        </tank>\n")
    return out + "    </propulsion>\n"


def flight_control():
    rad = math.radians
    out = "    <flight_control name=\"Learjet 35A\">\n        <channel name=\"Controls\">\n"
    out += written.surface("Elevator", ["fcs/elevator-cmd-norm"], -rad(16), rad(15), "fcs/elevator-pos-rad")
    # The stabilizer, run by the pitch trim at its own rate; the pitch trim's
    # -1 is its full nose-up travel, as the elevator's command's is.
    out += written.kinematic("Stabilizer Trim", "fcs/pitch-trim-cmd-norm", [-1, 1], [0, STAB_TRAVEL_S],
                             "fcs/stabilizer-trim-norm")
    out += ("            <aerosurface_scale name=\"Stabilizer\">\n"
            "                <input>fcs/stabilizer-trim-norm</input>\n"
            f"                <range><min>{-rad(STAB_NOSE_UP_DEG):.4f}</min><max>{rad(STAB_NOSE_DOWN_DEG):.4f}</max></range>\n"
            "                <output>fcs/stabilizer-pos-rad</output>\n"
            "            </aerosurface_scale>\n")
    # The AFM's take-off setting for where the centre of gravity is, as a
    # pitch trim - positive nose up, as glideslope's controls have it - for
    # whoever sets it before take-off.
    rows = "".join(f"                            {mac(f):.2f}\t{(deg - STAB_ZERO_DEG) / STAB_NOSE_UP_DEG:.4f}\n"
                   for f, deg in TAKEOFF_TRIM)
    out += ("            <fcs_function name=\"Pitch Trim Takeoff Norm\">\n"
            "                <function>\n"
            "                    <table>\n"
            "                        <independentVar>inertia/cg-x-in</independentVar>\n"
            f"                        <tableData>\n{rows}                        </tableData>\n"
            "                    </table>\n"
            "                </function>\n"
            "            </fcs_function>\n")
    out += written.surface("Aileron", ["fcs/aileron-cmd-norm", "fcs/roll-trim-cmd-norm"], -rad(18), rad(18),
                           "fcs/left-aileron-pos-rad")
    out += ("            <pure_gain name=\"Right Aileron\">\n"
            "                <input>-fcs/left-aileron-pos-rad</input>\n"
            "                <gain>1</gain>\n"
            "                <output>fcs/right-aileron-pos-rad</output>\n"
            "            </pure_gain>\n")
    out += written.yaw_damper(YAW_DAMPER_GAIN)
    out += written.surface("Rudder", ["fcs/rudder-cmd-norm", "fcs/yaw-trim-cmd-norm", "fcs/yaw-damper"], -rad(30),
                           rad(30), "fcs/rudder-pos-rad")
    out += written.kinematic("Flaps", "fcs/flap-cmd-norm", FLAP_DEGREES, [0, 3, 4, 6], "fcs/flap-pos-deg")
    out += written.kinematic("Gear", "gear/gear-cmd-norm", [0, 1], [0, 5], "gear/gear-pos-norm")
    out += written.kinematic("Spoilers", "fcs/speedbrake-cmd-norm", [0, 1], [0, 2], "fcs/speedbrake-pos-norm")
    return out + "        </channel>\n    </flight_control>\n"


def lift_table(indent):
    """The lift by angle of attack and flaps: the slope from the lift at no
    incidence and each setting's flap lift, to its greatest, and past it a
    fall."""
    curves = []
    for lift, peak in zip(FLAP_LIFT, MAX_LIFT):
        base = ZERO_ALPHA_LIFT + lift
        stall = (peak - base) / LIFT_SLOPE
        curves.append([(-0.30, base - LIFT_SLOPE * 0.30), (0.0, base), (stall, peak), (stall + 0.10, peak - 0.35),
                       (0.60, 0.80), (1.57, 0.0)])

    def at(points, alpha):
        for (a0, c0), (a1, c1) in zip(points, points[1:]):
            if a0 <= alpha <= a1:
                return c0 + (c1 - c0) * (alpha - a0) / (a1 - a0)
        return points[-1][1]

    alphas = sorted({round(a, 4) for c in curves for a, _ in c} | {-1.57})
    head = f"{indent}            \t" + "\t".join(str(d) for d in FLAP_DEGREES) + "\n"
    rows = "".join(f"{indent}        {a:.4f}\t" + "\t".join(f"{at(c, a):.4f}" for c in curves) + "\n"
                   for a in alphas)
    return (f"{indent}<table>\n"
            f"{indent}    <independentVar lookup=\"row\">aero/alpha-rad</independentVar>\n"
            f"{indent}    <independentVar lookup=\"column\">fcs/flap-pos-deg</independentVar>\n"
            f"{indent}    <tableData>\n{head}{rows}{indent}    </tableData>\n{indent}</table>\n")


def aerodynamics():
    t = "                    "
    w = written
    q, s, b, c = "aero/qbar-psf", "metrics/Sw-sqft", "metrics/bw-ft", "metrics/cbarw-ft"
    induced = 1.0 / (math.pi * ASPECT * SPAN_EFFICIENCY)
    mach_rows = [tuple(r.split("\t")) for r in airliner.mach_drag_rows(DRAG_DIVERGENCE, "").split("\n")]
    lift = [
        w.coefficient("CLalpha", "Lift_due_to_alpha_and_flaps", [q, s, "aero/function/kCLge", lift_table(t)]),
        w.coefficient("CLq", "Lift_due_to_pitch_rate", [q, s, "aero/ci2vel", "velocities/q-aero-rad_sec", CL_Q]),
        w.coefficient("CLde", "Lift_due_to_elevator", [q, s, "fcs/elevator-pos-rad", CL_DE]),
        w.coefficient("CLstab", "Lift_due_to_stabilizer", [q, s, "fcs/stabilizer-pos-rad", CL_STAB]),
        w.coefficient("CLspoilers", "Lift_lost_to_spoilers", [q, s, "fcs/speedbrake-pos-norm", -0.15]),
    ]
    drag = [
        w.coefficient("CD0", "Drag_at_zero_lift", [q, s, w.table1("aero/alpha-rad", [
            (-1.57, 1.5), (-0.26, 0.05), (0.0, ZERO_LIFT_DRAG), (0.22, ZERO_LIFT_DRAG), (0.35, 0.10),
            (1.57, 1.6)], t)]),
        w.coefficient("CDi", "Induced_drag", [q, s, "aero/cl-squared", "aero/function/kCDge", induced]),
        w.coefficient("CDflaps", "Drag_due_to_flaps", [q, s, w.table1("fcs/flap-pos-deg",
                                                                      list(zip(FLAP_DEGREES, FLAP_DRAG)), t)]),
        w.coefficient("CDgear", "Drag_due_to_gear", [q, s, "gear/gear-pos-norm", GEAR_DRAG]),
        w.coefficient("CDmach", "Drag_due_to_mach", [q, s, w.table1("velocities/mach", mach_rows, t)]),
        w.coefficient("CDspoilers", "Drag_due_to_spoilers", [q, s, "fcs/speedbrake-pos-norm", 0.8 * ZERO_LIFT_DRAG]),
        w.coefficient("CDbeta", "Drag_due_to_sideslip", [q, s, "aero/mag-beta-rad", 0.25]),
        w.coefficient("CDde", "Drag_due_to_elevator", [q, s, "fcs/mag-elevator-pos-rad", 0.03]),
    ]
    side = [
        w.coefficient("CYb", "Side_force_due_to_beta", [q, s, "aero/beta-rad", CY_BETA]),
        w.coefficient("CYdr", "Side_force_due_to_rudder", [q, s, "fcs/rudder-pos-rad", CY_DR]),
    ]
    roll = [
        w.coefficient("Clb", "Roll_moment_due_to_beta", [q, s, b, "aero/beta-rad", w.table1("aero/alpha-rad", CL_BETA, t)]),
        w.coefficient("Clp", "Roll_moment_due_to_roll_rate", [q, s, b, "aero/bi2vel", "velocities/p-aero-rad_sec", CL_P]),
        w.coefficient("Clr", "Roll_moment_due_to_yaw_rate", [q, s, b, "aero/bi2vel", "velocities/r-aero-rad_sec", CL_R]),
        w.coefficient("Clda", "Roll_moment_due_to_ailerons", [q, s, b, "fcs/left-aileron-pos-rad", 2.0 * CL_DA]),
        w.coefficient("Cldr", "Roll_moment_due_to_rudder", [q, s, b, "fcs/rudder-pos-rad", CL_DR]),
    ]
    pitch = [
        w.coefficient("Cm0", "Pitch_moment_at_zero_lift", [q, s, c, CM_ZERO]),
        w.coefficient("Cmalpha", "Pitch_moment_due_to_alpha", [q, s, c, "aero/alpha-rad", CM_ALPHA]),
        w.coefficient("Cmq", "Pitch_moment_due_to_pitch_rate", [q, s, c, "aero/ci2vel", "velocities/q-aero-rad_sec", CM_Q]),
        w.coefficient("Cmadot", "Pitch_moment_due_to_alpha_rate", [q, s, c, "aero/ci2vel", "aero/alphadot-rad_sec", CM_ADOT]),
        w.coefficient("Cmde", "Pitch_moment_due_to_elevator", [q, s, c, "fcs/elevator-pos-rad", CM_DE]),
        w.coefficient("Cmstab", "Pitch_moment_due_to_stabilizer", [q, s, c, "fcs/stabilizer-pos-rad", CM_STAB]),
        w.coefficient("Cmflaps", "Pitch_moment_due_to_flaps", [q, s, c, w.table1("fcs/flap-pos-deg", [
            (d, FLAP_PITCH * d / 40.0) for d in FLAP_DEGREES], t)]),
    ]
    yaw = [
        w.coefficient("Cnb", "Yaw_moment_due_to_beta", [q, s, b, "aero/beta-rad", w.table1("aero/alpha-rad", CN_BETA, t)]),
        w.coefficient("Cnp", "Yaw_moment_due_to_roll_rate", [q, s, b, "aero/bi2vel", "velocities/p-aero-rad_sec", CN_P]),
        w.coefficient("Cnr", "Yaw_moment_due_to_yaw_rate", [q, s, b, "aero/bi2vel", "velocities/r-aero-rad_sec", CN_R]),
        w.coefficient("Cndr", "Yaw_moment_due_to_rudder", [q, s, b, "fcs/rudder-pos-rad", CN_DR]),
    ]
    windmill = airliner.windmill_function(2, FAN_IN, 0.4, "            ") + "\n"
    stalls = [(peak - (ZERO_ALPHA_LIFT + lift)) / LIFT_SLOPE for lift, peak in zip(FLAP_LIFT, MAX_LIFT)]
    limits = ("        <alphalimits unit=\"RAD\">\n            <min>-0.0873</min>\n"
              f"            <max>{max(stalls):.4f}</max>\n        </alphalimits>\n")
    return limits, w.axes((("LIFT", lift), ("DRAG", drag + [windmill]), ("SIDE", side), ("ROLL", roll),
                   ("PITCH", pitch), ("YAW", yaw)))


def airframe():
    return ("<?xml version=\"1.0\"?>\n"
            "<fdm_config name=\"Gates Learjet 35A\" version=\"2.0\" release=\"BETA\">\n"
            "    <fileheader>\n"
            "        <!-- glideslope: written by tools/make_learjet35a.py, which says where each\n"
            "             number comes from. Do not edit it by hand. -->\n"
            "        <author>glideslope</author>\n"
            "        <filecreationdate>2026-09-19</filecreationdate>\n"
            "        <description>Gates Learjet 35A, TFE731-2-2B</description>\n"
            "    </fileheader>\n"
            + metrics() + mass_balance() + ground_reactions() + propulsion() + flight_control()
            + with_limits() + "</fdm_config>\n")


def with_limits():
    """The aerodynamics, her alpha limits first."""
    limits, axes = aerodynamics()
    return axes.replace("    <aerodynamics>\n", "    <aerodynamics>\n" + limits, 1)


def engine():
    text = (PINNED / "engine" / "Tay-620.xml").read_text()
    text = airliner.replace_once(text, r"<turbine_engine name=\"Tay-620\">",
                                 f"<turbine_engine name=\"{ENGINE}\">\n"
                                 "  <!-- glideslope: JSBSim's Tay-620 made the Learjet 35A's TFE731-2 by\n"
                                 "       tools/make_learjet35a.py, which made it. Do not edit it by hand. -->",
                                 "the engine's name", SCRIPT)
    text = airliner.replace_once(text, r"<milthrust>\s*13847\.7\s*</milthrust>",
                                 f"<milthrust> {THRUST_LB:.0f} </milthrust>", "the thrust", SCRIPT)
    idle = fighter.table(text, "IdleThrust")
    for name, rows in (("IdleThrust", fighter.idle_table(idle)),
                       ("MilThrust", fighter.thrust_table(LAPSE_EXPONENT, LAPSE_THROTTLE_RATIO, LAPSE_FALL,
                                                          0.0, idle))):
        text = airliner.replace_once(
            text, r'(<function name="' + name + r'">\s*<table>.*?<tableData>\s*\n).*?(\n\s*</tableData>)',
            lambda m: m.group(1) + rows + m.group(2), f"the {name} table", SCRIPT)
    return text


def outputs():
    return {
        OUT / "aircraft" / MODEL / f"{MODEL}.xml": side_force.with_side_force_tapered(alpha_rate.with_unkeyed_terms_on_qbar_uw(
            alpha_rate.with_alpha_terms_on_qbar_uw(
            alpha_rate.with_qbar_uw(airframe(), "make_learjet35a"), "make_learjet35a",
            {"PITCH": ["aero/coefficient/Cmalpha"],
             "LIFT": ["aero/coefficient/CLalpha"],
             "DRAG": ["aero/coefficient/CD0"]}), "make_learjet35a",
            {"LIFT": ["aero/coefficient/CLq",
             "aero/coefficient/CLde",
             "aero/coefficient/CLstab",
             "aero/coefficient/CLspoilers"],
             "PITCH": ["aero/coefficient/Cm0",
             "aero/coefficient/Cmq",
             "aero/coefficient/Cmde",
             "aero/coefficient/Cmstab",
             "aero/coefficient/Cmflaps"]}), "make_learjet35a"),
        OUT / "engine" / f"{ENGINE}.xml": engine(),
        OUT / "engine" / "direct.xml": (PINNED / "engine" / "direct.xml").read_text(),
    }


if __name__ == "__main__":
    sys.exit(airliner.main(ground.airframe_damped(outputs(), SCRIPT), SCRIPT))
