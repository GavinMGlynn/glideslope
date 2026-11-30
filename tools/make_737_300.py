#!/usr/bin/env python3
"""make_737_300.py - glideslope's Boeing 737-300, made from JSBSim's 737.

JSBSim's 737, as pinned in ext/jsbsim, is a 737 Classic: its 94.7 ft span is
the -300, -400 and -500's, and its CFM56 engines of 20,000 lb are the
CFM56-3B1 that only the -300 and -500 had. Its figures here are the -300's,
from Boeing's 737 Airplane Characteristics for Airport Planning (D6-58325-6,
revision E, 2023) and the FAA's type certificate data sheet A16WE, in
assets/figures/737-300.xml.

This script writes the model into assets/jsbsim/ from the pinned files with
the changes below and nothing else. The committed output is checked against
it by a test; to change the aircraft, change this script and run it.

    python3 tools/make_737_300.py           write the files
    python3 tools/make_737_300.py --check   exit 1 if what is committed differs

The changes, and what each is for:

  Thrust reversers, added (aircraft/737-300/737-300.xml)
                        The model had none, and a wet runway's landing is
                        stopped with them (AC 25-32, section 10): on
                        both CFM56-3s, a translating sleeve over cascades,
                        a channel deploying them on the reverse lever with
                        the weight on the wheels, reversing 0.31 of the
                        engine's thrust - see tools/airliner.py.

  Airframe (aircraft/737-300/737-300.xml)
    No network sockets  The model opened a telnet port, 5137, and a UDP port,
                        5139, for programs to drive it, whenever it was loaded;
                        glideslope's aircraft talk to nothing but glideslope.
    Weights and loading The planning document's operating empty weight for the
                        135,000 lb take-off weight, 72,540 lb, where the model
                        had 83,000, more than any 737 Classic's; a payload at
                        the centre of gravity, which the model had nowhere to
                        put; and its three fuel tanks at the centre of gravity
                        too. They were 120 to 160 in ahead of it, so that a
                        take-off's fuel moved it forward by a fifth of the
                        wing's chord and the elevator could not raise the nose
                        to the stall.
    Flaps in degrees    The model's flaps ran through eight equal steps of its
                        normalised position; the 737's detents are 1, 2, 5, 10,
                        15, 25, 30 and 40 degrees, and the figures name them.
                        The flaps now travel in degrees, and the normalised
                        position the lift tables read is each detent's step, as
                        it was.
    Leading edge devices
                        The 737's slats and Krueger flaps come out with flaps 1
                        and let the wing reach a greater angle before it
                        stalls; the model's wing stalled at 13 degrees whatever
                        its flaps. From flaps 1 its lift slope now carries on to
                        LEADING_EDGE_STALL_ALPHA (17 degrees); at 135,000 lb
                        with flaps 5 it stalls at 131 knots, and its take-off
                        speeds are a 737-300's, where they were 20 knots fast.
    Alpha limits, added The angles of attack JSBSim's trim searches, which
                        without them are -5 to 20 degrees: past the clean
                        wing's stall at 13, where her lift falls, the trim
                        saw no lift enough at either end and failed even
                        where she flies, clean at the plan's slowest (172 kt
                        at 96,540 lb). They are -5 degrees to
                        LEADING_EDGE_STALL_ALPHA, the greatest angle any
                        setting of her flaps reaches before it stalls;
                        nothing else in the model reads them.
    Drag_due_to_flaps   The model's flap drag rose in proportion to the
                        detent's step, so that flaps 5, the third of eight, had
                        more than a third of full flap's; it is now the leading
                        edge devices' LEADING_EDGE_DRAG from flaps 1, and the
                        flaps' growing as their deflection to the power 1.5 to
                        the model's 0.059 at 40 degrees. With the model's, the
                        one-engine climb at V2 fell to 1.4%, short of the 2.4%
                        FAR 25 demands. LEADING_EDGE_DRAG is what the take-off
                        runway length and that climb, together, need.
    Drag_of_windmilling_engines, added
                        JSBSim's turbine gives a stopped engine neither thrust
                        nor drag; its fan windmills, with a drag area of about
                        0.4 of the CFM56-3's 60 in fan's frontal area - an
                        estimate of the kind Torenbeek's method gives.
    Drag_due_to_mach    The model's drag rose from nothing at Mach 0.79 to
                        0.023 at Mach 1.1, a tenth of a swept wing's slope past
                        its drag divergence; it is now Lock's fourth-power
                        rise from DRAG_DIVERGENCE.
    Main wheels' braking friction 0.8 -> 0.5
                        JSBSim takes a wheel's static friction as its braking
                        coefficient at full brake, anti-skid assumed; 0.8
                        stopped a rejected take-off at two-thirds of a g, where
                        a dry runway gives about half that.

  Engine (engine/CFM56-3B1.xml, from JSBSim's CFM56.xml)
    Thrust with height and speed
                        JSBSim's generic turbofan table kept 93% of the static
                        thrust at Mach 0.2 and 42% at 30,000 ft and Mach 0.8,
                        where a high-bypass engine keeps about 80% and 25%: at
                        full throttle at 35,000 ft the model flew past Mach
                        0.85. The table is now Mattingly's lapse (see
                        tools/airliner.py).
    bleed 0.04 -> 0      The planning document's take-off runway lengths are
                        for "no engine airbleed for air conditioning".

The thruster (engine/direct.xml) is copied unchanged.

**The alpha-rate terms on the dynamic pressure without its sideways part**
(tools/alpha_rate.py, JSBSim issue #89): braked to a stop in a crosswind, her
angle of attack is undefined, its rate swings, and multiplied by the whole
dynamic pressure it pitched her by tens of degrees a second.

**Her pitch terms keyed to the angle of attack on the dynamic pressure without
its sideways part** (alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-15):
Cmalpha. Standing or slowing in a crosswind her angle of attack, atan2(w, u),
is any angle at all - 89 to 92 degrees standing on her brakes in 15 kt across -
and on the whole dynamic pressure, which counts the crosswind, it pitched her
nose down by up to 10,500 ft-lb; on aero/qbarUW-psf, nothing. Her wing is
swept, about 25 degrees at the quarter chord, where issue #89 did not look;
simple sweep theory (NACA Report 863; alpha_rate.py's docstring) puts the part
of a beam wind's moment that goes with the angle of attack near nothing
standing, as qbarUW does, where on qbar it is as large as the undefined angle
makes it. Standing, qbarUW is the nearer; in flight, at a few degrees of
sideslip, the two differ by its cosine squared, and the theory's pressure lies
between them, under 1% from either (alpha_rate.py).

**Her lift keyed to the angle of attack on the same dynamic pressure**
(alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-15): CLalpha, with her flaps'
columns in it. Standing on her brakes in 15 kt straight across, her angle of
attack, atan2(w, u), was -85 to 95 degrees, and on the whole dynamic pressure,
which counts the crosswind, the term lifted her by up to 690 lb either way; on
aero/qbarUW-psf, nothing. JSBSim issue #89's guidance, written into the
FlightGear wiki's "JSBSim Aerodynamics": QBarUW "is more appropriate for CL
than the generic QBar" - a wing's lift is made by the air in the plane of u and
w. Her wing is swept, about 25 degrees at the quarter chord: the sweep argument
above (simple sweep theory, NACA Report 863) holds for the lift of the same
wing as for its moment - standing, qbarUW is the nearer; in flight, at a few
degrees of sideslip, the two are under 1% apart. Her lift terms not keyed to
the angle of attack (dCLflap and CLde) were not this change's: they are moved
below (2026-10-23).

**Her wing's drag keyed to the angle of attack on the same dynamic pressure**
(alpha_rate.with_alpha_terms_on_qbar_uw, 2026-10-16): CD0, her drag against the
angle of attack. Standing on her brakes in 15 kt straight across, her angle of
attack, atan2(w, u), was 0 to 96 degrees, and on the whole dynamic pressure,
which counts the crosswind, it drew her along the beam wind by up to 1,340 lb;
on aero/qbarUW-psf, nothing. The same reasoning as her lift's, above: a wing's
drag at its angle of attack is made by the air in the plane of u and w, and the
sideways part runs along its span - the drag that rolled the J-3 Cub onto her
wing standing in a beam wind (make_j3cub.py). In flight, at a few degrees of
sideslip, the two differ by its cosine squared. Her wing is swept: moved on the
same argument as her lift, simple sweep theory
(alpha_rate.with_alpha_terms_on_qbar_uw).

**Her lift terms not keyed to the angle of attack on the dynamic pressure
without its sideways part** (alpha_rate.with_unkeyed_terms_on_qbar_uw,
2026-10-23, with_alpha_terms_on_qbar_uw for a lift with pitch rate whose
coefficient the angle picks): dCLflap and CLde. On the whole dynamic pressure
they counted the crosswind standing. Standing on her brakes with her engines
stopped in 15 kt straight across, a lifting control set one at a time, they
lifted her by up to 911 lb (flaps down); now under 0.1 lb at every setting (the
standing test in tests/unit/test_departure.cpp). JSBSim issue #89's guidance
puts the whole of CL on QBarUW; alpha_rate.py says why, for swept surfaces too.
In flight, at a few degrees of sideslip, the two differ by its cosine squared.

**Her pitching moments not keyed to the angle of attack on the dynamic pressure
without its sideways part** (alpha_rate.with_unkeyed_terms_on_qbar_uw,
2026-10-28): Cmde and Cmq. On the whole dynamic pressure they counted the
crosswind standing, as her lift did. Standing on her brakes with her engines
stopped in 15 kt straight across, a control set one at a time, they pitched her
by up to 4,045 ft-lb (stick forward); now by 0.51 ft-lb at most (the standing
test in tests/unit/test_departure.cpp). The FlightGear wiki's guidance from
JSBSim issue #89 puts Cm on QBarUW; alpha_rate.py says why, for swept surfaces
too. In flight, at a few degrees of sideslip, the two differ by its cosine
squared.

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
of a damping sized for all of her. Her worst c dt / m_eff was 3.71 at a wing tip;
past 2 the 120 Hz step reverses the point's speed instead of taking it off,
and leaned on a tip an aeroplane was thrown off it. Every contact is now
under 2 (ctest: every_models_contacts_are_damped_within_what_a_120_hz_step_holds).
"""

import re
import sys

import alpha_rate
import side_force
import airliner
import ground
from airliner import OUT, PINNED

SCRIPT = "make_737_300"
# The engines with thrust reversers, by JSBSim's index: both CFM56-3s, a translating sleeve over cascades
# (tools/airliner.py, before reverser_channel, says what each is and where from).
REVERSERS = (0, 1)
MODEL = "737-300"
ENGINE = "CFM56-3B1"
OPERATING_EMPTY_LBS = 72540
EMPTY_CG_X_IN = 639
FLAP_DETENTS_DEG = [0, 1, 2, 5, 10, 15, 25, 30, 40]
DRAG_DIVERGENCE = 0.79
LEADING_EDGE_STALL_ALPHA = 0.30
LEADING_EDGE_DRAG = 0.007
FULL_FLAP_DRAG = 0.059
FAN_DIAMETER_IN = 60.0
WINDMILL_DRAG = 0.4
BRAKING_FRICTION = "0.50"

# **The airframe, so that a wheels-up landing meets the runway.** JSBSim gives
# a retracted wheel no force, and this model had nothing else to touch the
# ground with: landed with its wheels up it passed through the runway and was
# 700 ft under it half a minute later.
#
# The points are measured from this aeroplane's own visual mesh by
# tools/ground.py; see its docstring for how, and why the mesh is a better
# source than any flight model that could be found. This aeroplane is the one
# the method is checked against, because FlightGear's own 737-300 flight model
# (FGAddon r21588) carries a belly and so gives an answer to compare with: it
# puts the belly 43.7 in above the wheel contact where the mesh says 50.3, the
# two agreeing to 6.5 in on a 33 m aeroplane.
MAXIMUM_WEIGHT_LBS = 138500  # the -300's published maximum take-off weight


def replace_once(text, pattern, replacement, what):
    return airliner.replace_once(text, pattern, replacement, what, SCRIPT)


def lift_rows(stall_alpha):
    """The model's lift curve, flaps up, and with the leading edge devices out
    from flaps 1: the same slope, 4.35 a radian, to `stall_alpha`."""
    clean = [(-0.20, -0.68), (0.00, 0.20), (0.23, 1.20), (0.46, 0.20)]

    def interpolate(curve, alpha):
        for (a0, c0), (a1, c1) in zip(curve, curve[1:]):
            if a0 <= alpha <= a1:
                return c0 + (c1 - c0) * (alpha - a0) / (a1 - a0)
        raise ValueError(alpha)

    slope = (1.20 - 0.20) / 0.23
    peak = 0.20 + slope * stall_alpha
    slats = [(-0.20, -0.68), (0.00, 0.20), (stall_alpha, peak), (stall_alpha + 0.23, peak - 1.0)]
    alphas = sorted({a for a, _ in clean} | {a for a, _ in slats})
    rows = ["                                        0.0\t1.0"]
    for alpha in alphas:
        c = interpolate(clean, alpha) if alpha <= 0.46 else 0.20
        s = interpolate(slats, alpha) if alpha <= slats[-1][0] else slats[-1][1]
        rows.append(f"                              {alpha:.3f}\t{c:.4f}\t{s:.4f}")
    return "\n".join(rows)


def flap_drag(deg):
    if deg == 0:
        return 0.0
    return LEADING_EDGE_DRAG + (FULL_FLAP_DRAG - LEADING_EDGE_DRAG) * (deg / 40.0) ** 1.5


def engine():
    text = (PINNED / "engine" / "CFM56.xml").read_text()
    text = replace_once(text, r"(<turbine_engine name=\"CFM56\">)",
                        r"\1\n  <!-- glideslope: JSBSim's CFM56 with the changes listed in\n"
                        r"       tools/make_737_300.py, which made it. Do not edit it by hand. -->",
                        "the engine's name")
    text = replace_once(text, r"<bleed>\s*0\.04\s*</bleed>", "<bleed>           0.00 </bleed>", "the bleed")
    return airliner.with_mattingly_thrust(text, SCRIPT)


def airframe():
    text = (PINNED / "aircraft" / "737" / "737.xml").read_text()
    text = replace_once(
        text, r"(<fileheader>)",
        r"\1\n        <!-- glideslope: this is JSBSim's 737 with the changes listed in\n"
        r"             tools/make_737_300.py, which made it. Do not edit it by hand. -->",
        "the file header")
    text = replace_once(text, r"\n <!-- this is the telnet interface -->\n <input port=\"5137\" />\n", "\n",
                        "the telnet port")
    text = replace_once(text, r"\n <!-- 6 properties input, \+ 1 for the time stamp -->\n <input port=\"5139\".*?</input>\n",
                        "\n", "the UDP input port")
    airliner.without_sockets(text, SCRIPT)

    text = replace_once(text, r"<emptywt unit=\"LBS\">\s*83000 </emptywt>",
                        f"<emptywt unit=\"LBS\">      {OPERATING_EMPTY_LBS} </emptywt>", "the empty weight")
    text = replace_once(
        text, r"(            <z> -40 </z>\n        </location>\n)(    </mass_balance>)",
        r'\1        <pointmass name="Payload">' "\n"
        r'            <weight unit="LBS"> 0 </weight>' "\n"
        r'            <location unit="IN">' "\n"
        rf'                <x> {EMPTY_CG_X_IN} </x>' "\n"
        r'                <y>   0 </y>' "\n"
        r'                <z> -40 </z>' "\n"
        r'            </location>' "\n"
        r'        </pointmass>' "\n" r"\2", "the mass balance")
    text, n = re.subn(r"(<tank type=\"FUEL\"><!-- (?:Left wing|Right wing|Center) tank -->\s*<location unit=\"IN\">\s*<x>)\s*\d+\s*(</x>)",
                      rf"\g<1> {EMPTY_CG_X_IN} \2", text)
    if n != 3:
        raise SystemExit(f"{SCRIPT}: found {n} fuel tanks, not 3 - has the pinned model changed?")
    text = replace_once(text, r"<engine file=\"CFM56\">(.*?)<engine file=\"CFM56\">",
                        rf'<engine file="{ENGINE}">\1<engine file="{ENGINE}">', "the engines")
    for side in ("Left", "Right"):
        text = replace_once(
            text, r"(<contact name=\"" + side + r" Main Gear\" type=\"BOGEY\">.*?<static_friction>)\s*0\.80\s*(</static_friction>)",
            rf"\g<1> {BRAKING_FRICTION} \2", f"the {side.lower()} main gear's friction")

    # The airframe's own contacts, so that the aeroplane has something to land
    # on with its wheels up. See AIRFRAME above for where they come from.
    points = ground.contacts(MODEL, MAXIMUM_WEIGHT_LBS)
    text = replace_once(text, r"(\n)(    </ground_reactions>)",
                        "\n\n" + points.replace("\\", "\\\\") + r"\2",
                        "the airframe's contacts")

    positions = iter(FLAP_DETENTS_DEG)
    m = re.search(r"<kinematic name=\"Flaps Control\">.*?</kinematic>", text, re.S)
    if not m:
        raise SystemExit(f"{SCRIPT}: no flap kinematic - has the pinned model changed?")
    kinematic = re.sub(r"<position>[0-9.]+</position>", lambda _: f"<position>{next(positions)}</position>",
                       m.group(0))
    kinematic = kinematic.replace("<output>fcs/flap-pos-norm</output>", "<output>fcs/flap-pos-deg</output>")
    steps = len(FLAP_DETENTS_DEG) - 1
    table = "\n".join(f"                            {deg}\t{i / steps:.4f}" for i, deg in enumerate(FLAP_DETENTS_DEG))
    kinematic += ("\n\n            <fcs_function name=\"Flap Position Normalized\">\n"
                  "                <function>\n"
                  "                    <table>\n"
                  "                        <independentVar>fcs/flap-pos-deg</independentVar>\n"
                  "                        <tableData>\n" + table + "\n"
                  "                        </tableData>\n"
                  "                    </table>\n"
                  "                </function>\n"
                  "                <output>fcs/flap-pos-norm</output>\n"
                  "            </fcs_function>")
    text = text[:m.start()] + kinematic + text[m.end():]

    text = replace_once(
        text,
        r"(<description>Lift_due_to_alpha</description>.*?)<table>\s*<independentVar>aero/alpha-rad</independentVar>"
        r"\s*<tableData>.*?</tableData>\s*</table>",
        lambda mm: mm.group(1) + "<table>\n"
        "                          <independentVar lookup=\"row\">aero/alpha-rad</independentVar>\n"
        "                          <independentVar lookup=\"column\">fcs/flap-pos-deg</independentVar>\n"
        "                          <tableData>\n" + lift_rows(LEADING_EDGE_STALL_ALPHA) + "\n"
        "                          </tableData>\n"
        "                      </table>", "the lift curve")
    text = replace_once(text, r"(<aerodynamics>\n)",
                        lambda mm: mm.group(1) + "\n        <alphalimits unit=\"RAD\">\n"
                        "            <min>-0.0873</min>\n"
                        f"            <max>{LEADING_EDGE_STALL_ALPHA:.4f}</max>\n"
                        "        </alphalimits>\n", "the aerodynamics")
    rows = "\n".join(f"                              {deg}\t{flap_drag(deg):.4f}" for deg in FLAP_DETENTS_DEG)
    text = replace_once(
        text,
        r"(<description>Drag_due_to_flaps</description>\s*<product>\s*<property>aero/qbar-psf</property>\s*"
        r"<property>metrics/Sw-sqft</property>\s*)<property>fcs/flap-pos-norm</property>\s*<value>[0-9.]+</value>",
        lambda mm: mm.group(1) + "<table>\n"
        "                          <independentVar>fcs/flap-pos-deg</independentVar>\n"
        "                          <tableData>\n" + rows + "\n"
        "                          </tableData>\n"
        "                      </table>", "the flap drag")
    text = replace_once(
        text,
        r"(<description>Drag_due_to_mach</description>.*?<tableData>\n).*?(\n\s*</tableData>)",
        lambda mm: mm.group(1) + airliner.mach_drag_rows(DRAG_DIVERGENCE) + mm.group(2), "the Mach drag")
    text = replace_once(text, r"(\n\s*<function name=\"aero/coefficient/CDflap\">)",
                        lambda mm: "\n" + airliner.windmill_function(2, FAN_DIAMETER_IN, WINDMILL_DRAG) + "\n"
                        + mm.group(1), "the flap drag function")
    # The tail strike, measured from her visual model by tools/ground.py.
    return ground.with_tail_strike(
        text, MODEL, MAXIMUM_WEIGHT_LBS, script=SCRIPT)


def outputs():
    return {
        OUT / "aircraft" / MODEL / f"{MODEL}.xml": side_force.with_side_force_tapered(airliner.with_reversers(alpha_rate.with_unkeyed_terms_on_qbar_uw(
            alpha_rate.with_alpha_terms_on_qbar_uw(
            alpha_rate.with_qbar_uw(airframe(), "make_737_300"), "make_737_300",
            {"PITCH": ["aero/coefficient/Cmalpha"],
             "LIFT": ["aero/coefficient/CLalpha"],
             "DRAG": ["aero/coefficient/CD0"]}), "make_737_300",
            {"LIFT": ["aero/coefficient/dCLflap",
             "aero/coefficient/CLde"],
             "PITCH": ["aero/coefficient/Cmde",
             "aero/coefficient/Cmq"]}), REVERSERS, SCRIPT), "make_737_300"),
        OUT / "engine" / f"{ENGINE}.xml": engine(),
        OUT / "engine" / "direct.xml": (PINNED / "engine" / "direct.xml").read_text(),
    }


if __name__ == "__main__":
    sys.exit(airliner.main(ground.airframe_damped(outputs(), SCRIPT), SCRIPT))
