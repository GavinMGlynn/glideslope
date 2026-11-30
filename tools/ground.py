#!/usr/bin/env python3
"""ground.py - the points of an aeroplane's airframe that can touch the ground.

JSBSim gives a retracted wheel no force, so an aeroplane whose only contacts
are its undercarriage falls through the runway when it is landed with the
wheels up. What it should come down on is its airframe: the belly, the wing
tips, the nose and the tail. This measures those from the aeroplane's own
visual mesh, which is the airframe, rather than placing them by hand from a
published length.

**Why the mesh and not the flight model.** The hunt for JSBSim models carrying
these points ran over FGAddon, FGMEMBERS, JSBSim's own aircraft and two
university mirrors of them, and found one belly in total - the 737-300's. The
mesh, by contrast, is already here for every one of the aircraft, is the
shape the player sees, and is scaled right: no mesh this reads is more than
0.8% from its aeroplane's published length, once a nose boom is set aside.
check() holds every one of them to that, and to its published span less
tightly, because a model carries wingtip lights a published span does not.

**How the height is anchored, and why it needs no alignment.** A mesh is drawn
in its own frame and `assets/models/alignment.txt` records where that frame
sits on the flight model - but the z of that fit carries a residual of up to
2.5 m, which is the size of the very number wanted here. So z is not taken
from it. Every mesh here draws its undercarriage extended, so the lowest point
of the mesh is a tyre touching the ground, and the height of a point above the
tyres is a difference *within one mesh*, in which the alignment offset cancels
exactly. That difference is added to the flight model's own wheel contact z.
Only x and y come from the alignment, where a foot of error moves a belly
point along the belly and changes nothing.

**Checked against the one aeroplane whose answer is known.** FlightGear's
JSBSim 737-300 puts its belly 43.7 in above the wheel contact. Measured this
way from the 737-300 mesh, with no reference to that model at all, the belly
comes out 50.3 in above it: the two agree to 6.6 in on a 33 m aeroplane.
check() below holds that agreement, and ctest runs it as
the_airframe_contacts_measured_from_the_meshes_agree_with_what_is_published.

**Telling the undercarriage from the belly.** The lowest thing at the main
gear station is the wheels, not the airframe, so the legs have to come out of
the measurement, and they cannot be found by looking near the flight model's
own contacts: the B-2's mesh draws its nose leg 100 in forward of where its
flight model puts the nose wheel. They are found from the shape instead. The
lowest point is taken at each of `STATIONS` stations along the fuselage, which
gives a profile of the underside with a deep notch wherever a leg or a bay
reaches down towards the ground. The typical belly height is the median of
that profile over the flat run of the belly, where a majority of stations are
belly whatever the aeroplane, and any station lower than `GEAR_SHARE` of it is
over the undercarriage and is dropped. What is left is belly, and the nose and tail ends of it are the nose
and tail contacts.
"""

import math
import pathlib
import struct
from xml.etree import ElementTree

ROOT = pathlib.Path(__file__).resolve().parent.parent
MODELS = ROOT / "assets" / "models"
JSBSIM = ROOT / "assets" / "jsbsim" / "aircraft"

# **What an airframe scraping a runway is held by.** Aluminium sliding on dry
# concrete has a friction coefficient near 0.4, and that is the number this
# project states and uses for every airframe contact. It decides how far a
# gear-up landing slides: at 0.4 g an aeroplane touching down at 117 knots
# runs about 460 m, which is the order real gear-up landings are recorded at.
# The value it replaced was JSBSim's own rolling friction of 0.02, a tyre's,
# left on the A320's wingtips and nacelles by the model it came from, which
# ran that landing out to 11 km.
SCRAPE_FRICTION = 0.4

MESH_MAGIC = b"GSMESH\0"
UNITS = {"IN": 0.0254, "FT": 0.3048, "M": 1.0}
IN = 0.0254

# How many stations the underside is measured at along the fuselage.
STATIONS = 48
# A station lower than this share of the typical belly height is over the
# undercarriage, not the airframe.
GEAR_SHARE = 0.5
# How much of the span counts as keel. A belly contact is the lowest point of
# the narrow strip along the centreline, not of the whole fuselage: on a
# flying wing like the B-2 there is no fuselage to speak of, and a band wide
# enough to be one reaches out to where the body blends up into the wing.
CENTRE_SHARE = 0.06
# How far an airframe contact gives under the whole aeroplane's weight.
SINK_FT = 0.25

# A station holding fewer vertices than this is not a measurement. The B-2's
# mesh carries 6,875 vertices for a 52 m aeroplane, and at that density a
# station can hold two, whose lowest is wherever they happen to be - which is
# how a belly 47 in above the wheels first read as 130.
STATION_LEAST = 12
# The run of the length over which the belly is flat, and so where the typical
# belly height is taken. Outside it the nose and the tail rise, and including
# them puts the median above the belly - far enough above, on the B-2, that
# the real belly would be thrown away as undercarriage.
BELLY_FROM, BELLY_TO = 0.15, 0.65
# A station more than this many times the typical belly height above the
# wheels is no longer underside: it is the tail cone rising, or the fin.
UNDERSIDE = 2.0


def stiffness(weight_lbs):
    """(spring, damping) for an airframe contact under `weight_lbs`.

    An airframe is not a shock absorber, and a belly that sinks into concrete
    puts the centre of gravity under the runway. The spring is set so that the
    whole aeroplane's weight on one point compresses it a quarter of a foot,
    and the damping to critical for that spring, so it settles rather than
    bounces or rings.
    """
    spring = weight_lbs / SINK_FT
    mass_slugs = weight_lbs / 32.174
    return spring, 2.0 * math.sqrt(spring * mass_slugs)


def read_mesh(path):
    """The mesh's vertices in its own frame, metres."""
    data = path.read_bytes()
    if data[:len(MESH_MAGIC)] != MESH_MAGIC:
        raise ValueError(f"{path} is not a mesh")
    count = struct.unpack_from("<I", data, 8)[0]
    low = list(struct.unpack_from("<3f", data, 16))
    high = list(struct.unpack_from("<3f", data, 28))
    span = [max(high[i] - low[i], 1e-6) for i in range(3)]
    return [tuple(low[k] + q[k] / 65535.0 * span[k] for k in range(3))
            for q in (struct.unpack_from("<3H", data, 40 + i * 12)
                      for i in range(count))]


def alignment():
    """Each model's offset from its flight model's visual reference point."""
    out = {}
    for line in (MODELS / "alignment.txt").read_text().splitlines():
        if line and not line.startswith("#"):
            f = line.split()
            out[f[0]] = (float(f[1]), float(f[2]), float(f[3]))
    return out


def _triplet(element):
    scale = UNITS[element.get("unit", "IN").upper()]
    return tuple(float(element.find(a).text) * scale for a in ("x", "y", "z"))


def flight_model(model_id):
    """(VRP, wheel contact z) of a flight model, in metres and inches."""
    root = ElementTree.fromstring((JSBSIM / model_id / f"{model_id}.xml").read_bytes())
    vrp = _triplet(root.find("metrics/location[@name='VRP']"))
    wheels = [_triplet(c.find("location"))[2] / IN
              for c in root.findall("ground_reactions/contact")
              if c.get("type") == "BOGEY"]
    if not wheels:
        raise SystemExit(f"ground.py: {model_id} has no wheels to anchor to")
    # The wheels all touch the ground together; the lowest is the ground.
    return vrp, min(wheels)


def in_structural_frame(model_id, wheel_z=None):
    """The mesh's vertices in the flight model's structural frame, inches.

    +x aft, +y starboard, +z up, with z anchored so that the lowest point of
    the mesh - a tyre - sits at the flight model's wheel contact.
    """
    vrp, read_z = flight_model(model_id)
    wheel_z = read_z if wheel_z is None else wheel_z
    off = alignment()[model_id]
    points = read_mesh(MODELS / f"{model_id}.mesh")
    # The model is drawn at the VRP, moved by `off` in the body frame, which
    # is +x forward, +y starboard, +z down.
    out = [((vrp[0] - (p[0] + off[0])) / IN,
            (vrp[1] + (p[1] + off[1])) / IN,
            (vrp[2] - (p[2] + off[2])) / IN) for p in points]
    lowest = min(p[2] for p in out)
    lift = wheel_z - lowest
    return [(x, y, z + lift) for x, y, z in out], wheel_z


def _profile(points, wheel_z):
    """The underside's lowest point at each station, with the undercarriage
    dropped: (kept stations, every station, the typical belly height)."""
    xs = [p[0] for p in points]
    x0, x1 = min(xs), max(xs)
    half = max(abs(p[1]) for p in points)
    centre = [p for p in points if abs(p[1]) < CENTRE_SHARE * half]
    step = (x1 - x0) / STATIONS
    every = []
    for i in range(STATIONS):
        a = x0 + i * step
        band = [p for p in centre if a <= p[0] < a + step]
        if len(band) >= STATION_LEAST:
            every.append(min(band, key=lambda p: p[2]))
    if not every:
        raise SystemExit("ground.py: the mesh has no fuselage to measure")
    flat = [p for p in every
            if x0 + (x1 - x0) * BELLY_FROM <= p[0] <= x0 + (x1 - x0) * BELLY_TO]
    heights = sorted(p[2] - wheel_z for p in (flat or every))
    typical = heights[len(heights) // 2]
    kept = [p for p in every if p[2] - wheel_z > GEAR_SHARE * typical]
    return kept, every, typical


def derive(model_id, belly_stations=3, wheel_z=None):
    """The airframe's ground contacts for `model_id`, in structural inches.

    A nose, `belly_stations` points along the belly, two wing tips and a tail,
    named for what they are. Every one is measured; nothing is placed by hand.
    """
    points, wheel_z = in_structural_frame(model_id, wheel_z)
    kept, every, typical = _profile(points, wheel_z)
    half = max(abs(p[1]) for p in points)

    # The underside proper: the stations still near the belly's own height.
    # The nose and the tail are its two ends, and are where an aeroplane
    # touches first if it comes down nose low or tail low.
    low = [p for p in kept if p[2] - wheel_z < UNDERSIDE * typical]
    if len(low) < 3:
        raise SystemExit(f"ground.py: {model_id} has no underside to measure")
    x0, x1 = low[0][0], low[-1][0]

    out = [("NOSE", low[0])]
    for i in range(belly_stations):
        # Spread over the belly, clear of the nose and the tail.
        want = x0 + (x1 - x0) * (0.20 + 0.6 * i / max(belly_stations - 1, 1))
        out.append((f"BELLY_{i + 1}", min(low, key=lambda p: abs(p[0] - want))))
    for side, name in ((-1.0, "LEFT_WING_TIP"), (1.0, "RIGHT_WING_TIP")):
        tip = [p for p in points if p[1] * side > 0.94 * half]
        if tip:
            out.append((name, min(tip, key=lambda p: p[2])))
    out.append(("TAIL", low[-1]))

    # Two stations can land on the same vertex; a repeated contact is a
    # contact that says nothing, so they are dropped by name order.
    seen = set()
    unique = []
    for name, p in out:
        key = (round(p[0], 1), round(p[1], 1), round(p[2], 1))
        if key not in seen:
            seen.add(key)
            unique.append((name, p))
    return ([(n, round(p[0], 1), round(p[1], 1), round(p[2], 1)) for n, p in unique],
            wheel_z, typical, len(kept), len(every))


# **How far either side of the keel a flank contact is looked for**, as a share
# of the half span: beyond the keel's own strip (CENTRE_SHARE), out to where a
# fighter's underside still runs flat under its engines.
FLANK_SHARE = 0.3


def flanks(model_id, wheel_z=None):
    """Four contacts on the underside either side of the keel, in structural
    inches: on each side, the lowest point of the fore half and of the aft
    half of the underside, between the keel's strip and FLANK_SHARE of the
    half span. It is measured station by station, as _profile() measures the
    keel, and a station is dropped where it is over the undercarriage or no
    longer underside, by the same rules.

    **Why an aeroplane may need them.** The contacts derive() measures lie on
    the centreline and at the wing tips, and an aeroplane whose wing tips sit
    well above its belly rests on a line: it rolls from tip to tip as it
    slides. The F-15C did, ten degrees each way, and on Windows it rolled
    over and through the runway (tools/make_f15c.py). A fighter's belly is
    wide - two engines side by side, with the intakes outside them - and
    these are where it rests.
    """
    points, wheel_z = in_structural_frame(model_id, wheel_z)
    _kept, _every, typical = _profile(points, wheel_z)
    half = max(abs(p[1]) for p in points)
    xs = [p[0] for p in points]
    x0, x1 = min(xs), max(xs)
    step = (x1 - x0) / STATIONS
    out = []
    for side, name in ((-1.0, "LEFT"), (1.0, "RIGHT")):
        flank = [p for p in points if CENTRE_SHARE * half < p[1] * side < FLANK_SHARE * half]
        lows = []
        for i in range(STATIONS):
            a = x0 + i * step
            band = [p for p in flank if a <= p[0] < a + step]
            if len(band) >= STATION_LEAST:
                low = min(band, key=lambda p: p[2])
                if GEAR_SHARE * typical < low[2] - wheel_z < UNDERSIDE * typical:
                    lows.append(low)
        if len(lows) < 2:
            raise SystemExit(f"ground.py: {model_id} has no underside beside its keel")
        middle = (lows[0][0] + lows[-1][0]) / 2.0
        for part, which in (("FORE", [p for p in lows if p[0] < middle]),
                            ("AFT", [p for p in lows if p[0] >= middle])):
            p = min(which, key=lambda q: q[2])
            out.append((f"{name}_{part}_FLANK", round(p[0], 1), round(p[1], 1), round(p[2], 1)))
    return out


# **Where an aeroplane's tail strikes.** An aeroplane rotated on its main
# wheels pivots about the aft edge of their tyres, and its tail strikes at the
# least pitch at which anything of its airframe behind them reaches the
# ground: the angle, in the body frame, from the pivot to that point. Which
# point that is - a tail cone, a ventral fin, a tailpipe, a stabilator's tip,
# an aft fuselage - is the mesh's to say, not a guess about the type's shape.
#
# **The pivot is the mesh's own main wheels**, not the flight model's: the
# angle is a property of the airframe as drawn, and a mesh's undercarriage
# can sit metres from where the flight model puts its contacts (the
# 747-400's is up to 3.4 m out, alignment.txt). The point is then placed on
# the flight model by the same offset from its own main wheels, so that she
# strikes at the drawn angle on her own wheels.
#
# The main wheels are the lowest points off the centreline within
# MAIN_SEARCH_IN of the flight model's main wheels; their pivot, the aft-most
# of those within TYRE_BOTTOM_IN of the lowest. The undercarriage itself -
# the tyres' own rear, a bogie's aft wheels, its doors - is anything lower
# than GEAR_SHARE of the typical belly height above the pivot, the same rule
# _profile() drops it by.
MAIN_SEARCH_IN = 300.0
TYRE_BOTTOM_IN = 1.0
# Off the centreline, for finding main wheels: clear of a nose wheel's tyre.
MAIN_OFF_CENTRE_IN = 20.0
# A strike point further off the centreline than this is given its mirror
# image too, so that a rotated aeroplane meets the runway on both sides, as a
# symmetric airframe does, and does not roll on to one.
MIRROR_BEYOND_IN = 2.0


def wheel_contacts(model_id):
    """The flight model's contacts, (name, x, y, z, is_wheel), inches.

    A wheel is what Aircraft::contact_points() calls one: a BOGEY that
    retracts, steers or brakes. A tail skid written as a BOGEY is not.
    """
    root = ElementTree.fromstring((JSBSIM / model_id / f"{model_id}.xml").read_bytes())
    out = []
    for c in root.findall("ground_reactions/contact"):
        x, y, z = (v / IN for v in _triplet(c.find("location")))
        wheel = False
        if c.get("type") == "BOGEY":
            retracts = (c.findtext("retractable") or "0").strip() not in ("0", "")
            steer = c.find("max_steer")
            steers = steer is not None and abs(float(steer.text)) > 0.0
            brakes = (c.findtext("brake_group") or "NONE").strip().upper() != "NONE"
            wheel = retracts or steers or brakes
        out.append((c.get("name"), x, y, z, wheel))
    return out


def model_main_wheels(model_id):
    """(x, z) of the flight model's main wheels as Aircraft::stance pivots on
    them: the lowest contacts off the centreline, the aft-most of those."""
    cs = wheel_contacts(model_id)
    main_z = min(z for _n, _x, y, z, _w in cs if abs(y) > 1.0)
    main_x = max(x for _n, x, y, z, _w in cs if abs(y) > 1.0 and z < main_z + 1.0)
    return main_x, main_z


def model_strike(model_id):
    """(pitch, name) at which the flight model's tail strikes, as
    Aircraft::stance works it: the least angle, pivoting on the main wheels,
    to any contact behind them that is not a wheel. (None, None) if none."""
    main_x, main_z = model_main_wheels(model_id)
    best = (None, None)
    for name, x, _y, z, wheel in wheel_contacts(model_id):
        if x > main_x + 1.0 and not wheel:
            pitch = math.degrees(math.atan((z - main_z) / (x - main_x)))
            if best[0] is None or pitch < best[0]:
                best = (pitch, name)
    return best


def tail_strike(model_id):
    """Where the airframe strikes the runway when rotated on its main wheels.

    Returns (pitch, contacts): the pitch in degrees at which the airframe
    behind the mesh's main wheels first meets the ground, and that point as
    contacts on the flight model, (name, x, y, z) in structural inches - one
    on the centreline, or a mirrored pair.
    """
    points, _wheel_z = in_structural_frame(model_id)
    model_x, model_z = model_main_wheels(model_id)
    off = [p for p in points
           if abs(p[1]) > MAIN_OFF_CENTRE_IN and abs(p[0] - model_x) < MAIN_SEARCH_IN]
    tyre_z = min(p[2] for p in off)
    pivot_x = max(p[0] for p in off if p[2] < tyre_z + TYRE_BOTTOM_IN)
    _kept, _every, typical = _profile(points, tyre_z)
    behind = [p for p in points
              if p[0] > pivot_x + 1.0 and p[2] - tyre_z > GEAR_SHARE * typical]
    if not behind:
        raise SystemExit(f"ground.py: {model_id} has no airframe behind its main wheels")
    pitch, at = min((math.degrees(math.atan((p[2] - tyre_z) / (p[0] - pivot_x))), p)
                    for p in behind)
    x = round(model_x + at[0] - pivot_x, 1)
    z = round(model_z + at[2] - tyre_z, 1)
    y = round(abs(at[1]), 1)
    if y > MIRROR_BEYOND_IN:
        return pitch, [("LEFT_TAIL_STRIKE", x, -y, z), ("RIGHT_TAIL_STRIKE", x, y, z)]
    return pitch, [("TAIL_STRIKE", x, 0.0, z)]


def effective_mass(inertia, x, y):
    """The mass, in slugs, that a vertical force at (x, y) inches moves: the
    aeroplane's own, less what turning her about her centre of gravity gives
    way by. `inertia` is (cg_x, cg_y, ixx, iyy, weight): inches, slug ft^2,
    and the weight in pounds those moments of inertia are taken at, so that
    the mass and the inertias are one loading's.

    A wing tip 17 ft out on an aeroplane whose ixx is 18,000 slug ft^2 is
    pushed up by a force that mostly rolls her, and moves about 56 slugs, not
    her 1,004 (the F-35B's, empty).
    """
    cg_x, cg_y, ixx, iyy, weight_lbs = inertia
    dx, dy = (x - cg_x) / 12.0, (y - cg_y) / 12.0
    return 1.0 / (32.174 / weight_lbs + dy * dy / ixx + dx * dx / iyy)


# **What JSBSim's fixed step holds.** A contact's damper takes c v off the
# speed v of the point it acts at, and over one step dt that point gives way as
# a mass m_eff would (effective_mass()): its speed becomes v (1 - c dt / m_eff).
# Past c dt / m_eff = 2 that reverses the speed, larger each step, instead of
# taking it off. The simulation steps at 120 Hz (CLAUDE.md), which is JSBSim's
# own default too, and FlightGear's ground-reactions page warns that it is slow
# for a stiff contact (wiki.flightgear.org/JSBSim_GroundReactions).
STEP_S = 1.0 / 120.0
STEP_LIMIT = 2.0


def _number(element, what):
    if element is None:
        raise SystemExit(f"ground.py: the model has no {what}")
    return float(element.text)


def mass_balance(text):
    """(cg_x, cg_y, ixx, iyy, weight) of a flight model's `text` empty, as
    effective_mass() takes it: her empty centre of gravity in inches, her
    moments of inertia in slug ft^2, and her empty weight in pounds. Empty is
    the lightest she flies, and so the loading that moves least under a push
    and bounds the step."""
    mb = ElementTree.fromstring(text).find("mass_balance")
    for tag, unit in (("ixx", "SLUG*FT2"), ("iyy", "SLUG*FT2"), ("emptywt", "LBS")):
        got = (mb.find(tag).get("unit") or unit).upper()
        if got != unit:
            raise SystemExit(f"ground.py: {tag} is in {got}, not {unit}")
    location = mb.find("location")
    scale = UNITS[(location.get("unit") or "IN").upper()] / IN
    return (_number(location.find("x"), "empty x") * scale,
            _number(location.find("y"), "empty y") * scale,
            _number(mb.find("ixx"), "ixx"), _number(mb.find("iyy"), "iyy"),
            _number(mb.find("emptywt"), "empty weight"))


def step_figures(text):
    """Every contact of a flight model's `text`, as (name, type, c dt / m_eff):
    the larger of its damping and its rebound damping, against the mass a
    push at it moves, at the simulation's step. Under STEP_LIMIT the step
    holds it."""
    root = ElementTree.fromstring(text)
    inertia = mass_balance(text)
    out = []
    for c in root.findall("ground_reactions/contact"):
        location = c.find("location")
        scale = UNITS[(location.get("unit") or "IN").upper()] / IN
        x = float(location.find("x").text) * scale
        y = float(location.find("y").text) * scale
        damping = 0.0
        for tag in ("damping_coeff", "damping_coeff_rebound"):
            e = c.find(tag)
            if e is not None:
                if (e.get("unit") or "LBS/FT/SEC").upper() != "LBS/FT/SEC":
                    raise SystemExit(f"ground.py: {c.get('name')}'s {tag} is not in LBS/FT/SEC")
                damping = max(damping, float(e.text))
        out.append((c.get("name"), c.get("type"),
                    damping * STEP_S / effective_mass(inertia, x, y)))
    return out


def damped_for_the_mass_moved(text, script, keep=(), bogeys=()):
    """A flight model's `text` with every STRUCTURE contact damped critically
    for the mass a push at it moves (effective_mass(), at mass_balance()'s
    empty loading), for its own spring. `keep` names contacts left as their
    model had them; one past the step's limit must be named in PAST_THE_STEP
    with why, or check_damping() fails. `bogeys` names BOGEYs that are
    airframe all the same - a pinned model's wing tips written as gear that
    never retracts - to be damped as a STRUCTURE contact is; each must be
    found, and be a BOGEY.

    **Why.** An airframe contact damped critically for the whole aeroplane's
    mass is damped several times past critical at a wing tip, where a push
    mostly rolls her and moves a small part of her: c dt / m_eff there was
    6.0 on the C172P, and the step reverses a speed past 2. She rests on her
    wheels or her belly all the same, but leaned on a tip she is thrown off
    it - the F-35B was thrown 150 ft up, and went to NaN. Critical for the
    mass moved, c dt / m_eff is 2 sqrt(k / m_eff) dt, under 2 for every
    contact here (ctest's
    every_models_contacts_are_damped_within_what_a_120_hz_step_holds).

    **Every one, and not only those past the limit**: damped only past 2,
    the Mosquito's tail cone, at 1.76, kept her rocking on a wing tip for a
    minute; damped for the mass it moves, she settles in 1.8 s.
    """
    import re
    inertia = mass_balance(text)
    kept = set()
    airframe_bogeys = set()

    def redamp(m):
        block = m.group(0)
        element = ElementTree.fromstring(block)
        name = element.get("name")
        if name in bogeys:
            if element.get("type") != "BOGEY":
                raise SystemExit(f"{script}: {name} is not a BOGEY")
            airframe_bogeys.add(name)
        elif element.get("type") != "STRUCTURE":
            return block
        if name in keep:
            kept.add(name)
            return block
        location = element.find("location")
        scale = UNITS[(location.get("unit") or "IN").upper()] / IN
        x = float(location.find("x").text) * scale
        y = float(location.find("y").text) * scale
        spring = element.find("spring_coeff")
        if (spring.get("unit") or "LBS/FT").upper() != "LBS/FT":
            raise SystemExit(f"{script}: {name}'s spring is not in LBS/FT")
        damping = 2.0 * math.sqrt(float(spring.text) * effective_mass(inertia, x, y))
        block, n = re.subn(r"(<damping_coeff(?:_rebound)?\b[^>]*>)[^<]*(</damping_coeff)",
                           lambda d: f"{d.group(1)} {damping:.0f} {d.group(2)}", block)
        if n < 1:
            raise SystemExit(f"{script}: {name} has no damping to size")
        return block

    # Every <contact is met, whatever order its attributes are written in
    # (three BOGEYs here are written name first), or one would be passed over
    # silently.
    written = len(re.findall(r"<contact\b", text))
    text, matched = re.subn(r"<contact\b[^>]*>.*?</contact>", redamp, text, flags=re.S)
    if matched != written:
        raise SystemExit(f"{script}: matched {matched} of {written} contacts")
    if kept != set(keep):
        raise SystemExit(f"{script}: found no contacts named {sorted(set(keep) - kept)} to keep")
    if airframe_bogeys != set(bogeys):
        raise SystemExit(f"{script}: found no BOGEYs named {sorted(set(bogeys) - airframe_bogeys)} to damp")
    return text


def airframe_damped(outputs, script, keep=(), bogeys=()):
    """A make script's `outputs`, {path: text}, with its flight model - the
    one file at aircraft/<model>/<model>.xml - passed through
    damped_for_the_mass_moved(). Every other file is left as it is."""
    out = {}
    models = 0
    for path, text in outputs.items():
        if path.parent.parent.name == "aircraft" and path.name == f"{path.parent.name}.xml":
            text = damped_for_the_mass_moved(text, script, keep, bogeys)
            models += 1
        out[path] = text
    if models != 1:
        raise SystemExit(f"{script}: found {models} flight models among its outputs, not one")
    return out


def contact_elements(points, weight_lbs, indent="        "):
    """`points`, (name, x, y, z) in inches, as scraping JSBSim <contact>s.

    Each is damped critically for the whole aeroplane (stiffness()); a make
    script's outputs are then passed through airframe_damped(), which damps
    each for the mass it moves.
    """
    spring, damping = stiffness(weight_lbs)
    out = ""
    for name, x, y, z in points:
        out += (f'{indent}<contact type="STRUCTURE" name="{name}">\n'
                f'{indent}    <location unit="IN">\n'
                f'{indent}        <x> {x} </x>\n'
                f'{indent}        <y> {y} </y>\n'
                f'{indent}        <z> {z} </z>\n'
                f'{indent}    </location>\n'
                f'{indent}    <static_friction> {SCRAPE_FRICTION} </static_friction>\n'
                f'{indent}    <dynamic_friction> {SCRAPE_FRICTION} </dynamic_friction>\n'
                f'{indent}    <spring_coeff unit="LBS/FT"> {spring:.0f} </spring_coeff>\n'
                f'{indent}    <damping_coeff unit="LBS/FT/SEC"> {damping:.0f} </damping_coeff>\n'
                f'{indent}</contact>\n')
    return out


def with_tail_strike(text, model_id, weight_lbs, replacing=(), script="ground.py"):
    """A flight model's `text` with its tail strike, measured by tail_strike(),
    added to its ground reactions as scraping contacts.

    `replacing` names contacts behind the main wheels that strike before the
    airframe does - a hand-placed tail skid below the drawn tail - and are
    taken out: each must be there, once.
    """
    import re
    for name in replacing:
        text, n = re.subn(rf'\n *<contact type="[A-Z]+" name="{name}">(?:(?!</contact>).)*?</contact>',
                          "", text, flags=re.S)
        if n != 1:
            raise SystemExit(f"{script}: found {n} contacts named {name}, not one")
    _pitch, points = tail_strike(model_id)
    text, n = re.subn(r"(\n)( *</ground_reactions>)",
                      lambda m: m.group(1) + contact_elements(points, weight_lbs)
                      + m.group(2),
                      text, count=1)
    if n != 1:
        raise SystemExit(f"{script}: found no ground reactions to add a tail strike to")
    return text


def contacts(model_id, weight_lbs, indent="        ", wheel_z=None):
    """The airframe's contacts for `model_id`, as JSBSim <contact> elements.

    `weight_lbs` is the aeroplane's maximum weight, which sets how stiff the
    airframe has to be to hold it off the runway; see stiffness().
    """
    points, _wheels, _typical, _kept, _every = derive(model_id, wheel_z=wheel_z)
    return contact_elements(points, weight_lbs, indent)


# **What the meshes are checked against.** Each aeroplane's published overall
# length and wing span, in metres, so that a mesh cannot quietly be the wrong
# aeroplane or the wrong scale: the heights measured off it are only worth
# what its scale is worth.
PUBLISHED_M = {
    # aircraft:     (length, span, source)
    "737-300": (33.40, 28.88, "Boeing 737 Airplane Characteristics for Airport Planning D6-58325-6"),
    "747-400": (70.66, 64.44, "Boeing 747-400 Airplane Characteristics for Airport Planning D6-58326-1"),
    "b2": (21.03, 52.43, "USAF B-2 Spirit fact sheet"),
    "f22": (18.92, 13.56, "USAF F-22 Raptor fact sheet"),
    "f35b": (15.60, 10.67, "Lockheed Martin F-35B product card (2023)"),
}
# How far a mesh may be from its published length. Length is the strong
# evidence that a mesh is the aeroplane it says it is, and no mesh here is
# more than 0.8% out once a nose boom is excluded.
LENGTH_TOLERANCE = 0.02
# Span is held less tightly, because a model carries things a published span
# does not count: the F-35B's wingtip navigation lights put it 3.6% over,
# where its wing alone is 1.6% over, and the 747's wingtip is 1.5% out. The
# existing model test allows 6% for the same reason.
SPAN_TOLERANCE = 0.04

# FlightGear's own JSBSim 737-300 (FGAddon r21588) is the one flight model
# found anywhere that carries a belly contact, and so the one independent
# answer this method can be checked against. Its belly sits this far above its
# main wheel contact.
FLIGHTGEAR_737_BELLY_IN = 43.7
# How far the mesh's answer may be from FlightGear's.
BELLY_AGREEMENT_IN = 10.0


# How far a flight model's tail strike may be from her mesh's: the rounding
# of a contact to a tenth of an inch, and a wing tip or keel contact placed by
# the alignment that meets the ground within a fraction of a degree of the
# drawn tail (the B-2's wing tip, 0.15 degrees before it).
STRIKE_AGREEMENT_DEG = 0.25
# The flight models whose tail strike is not measured from a mesh, and why.
NO_TAIL_STRIKE_FROM_MESH = {
    "learjet35a": "no mesh; her ventral fin is measured off her maintenance manual's "
                  "drawing (tools/make_learjet35a.py)",
    "j3cub": "she stands on a tail wheel, her tail down already",
    "mosquito-fb6": "she stands on a tail wheel, her tail down already",
    "short_s23": "a flying boat, alighting on her hull and not on wheels",
}


def check():
    """Everything this module claims, checked. Returns the number of faults."""
    faults = []
    for model_id, (length_m, span_m, source) in sorted(PUBLISHED_M.items()):
        points, wheel_z, typical, kept, every = derive(model_id)
        mesh = read_mesh(MODELS / f"{model_id}.mesh")
        got_length = (max(p[0] for p in mesh) - min(p[0] for p in mesh))
        got_span = (max(p[1] for p in mesh) - min(p[1] for p in mesh))
        for what, got, want, allowed in (("length", got_length, length_m, LENGTH_TOLERANCE),
                                         ("span", got_span, span_m, SPAN_TOLERANCE)):
            off = abs(got - want) / want
            print(f"  {model_id:<9} {what:<6} {got:6.2f} m against {want:6.2f} m published"
                  f" ({off * 100:+.1f}%, up to {allowed * 100:.0f}%)  [{source}]")
            if off > allowed:
                faults.append(f"{model_id}'s mesh is {off * 100:.1f}% off its published {what}")
        # No airframe contact may sit at or below the wheels: one that did
        # would drag on every ordinary landing.
        for name, x, y, z in points:
            if z <= wheel_z:
                faults.append(f"{model_id}'s {name} is at or below the wheels")
        print(f"  {model_id:<9} belly {typical:.1f} in above the wheels; {len(points)} contacts"
              f" from {kept} of {every} stations")

    # The one independent answer there is to check against.
    _points, wheel_z, typical, _kept, _every = derive("737-300")
    off = abs(typical - FLIGHTGEAR_737_BELLY_IN)
    print(f"  737-300 belly {typical:.1f} in above the wheels against FlightGear's own "
          f"flight model at {FLIGHTGEAR_737_BELLY_IN} in: they differ by {off:.1f} in")
    if off > BELLY_AGREEMENT_IN:
        faults.append(f"the mesh and FlightGear's 737-300 differ by {off:.1f} in, more "
                      f"than the {BELLY_AGREEMENT_IN} in this method claims")

    # **Every nose-wheel aeroplane's tail strikes where its airframe would**:
    # her flight model, pivoting on its main wheels, first meets the ground
    # behind them at the pitch her mesh does, within STRIKE_AGREEMENT_DEG.
    struck = []
    for model_id in sorted(p.name for p in JSBSIM.iterdir() if p.is_dir()):
        if model_id in NO_TAIL_STRIKE_FROM_MESH:
            print(f"  {model_id:<12} tail strike not measured: "
                  f"{NO_TAIL_STRIKE_FROM_MESH[model_id]}")
            continue
        drawn, _points = tail_strike(model_id)
        modelled, name = model_strike(model_id)
        print(f"  {model_id:<12} tail strikes at {drawn:5.2f} degrees as drawn; "
              f"her flight model at {modelled:5.2f}, on {name}")
        if abs(modelled - drawn) > STRIKE_AGREEMENT_DEG:
            faults.append(f"{model_id}'s flight model strikes at {modelled:.2f} degrees on "
                          f"{name}, her airframe at {drawn:.2f}")
        struck.append(model_id)

    # **The space this walked, stated.**
    if len(PUBLISHED_M) != 5:
        faults.append(f"{len(PUBLISHED_M)} aircraft were checked, not the five derived this way")
    every = len([p for p in JSBSIM.iterdir() if p.is_dir()])
    print(f"  tail strikes: {len(struck)} of {every} flight models measured, "
          f"{len(NO_TAIL_STRIKE_FROM_MESH)} named")
    if every != 16 or len(struck) != 12 or len(struck) + len(NO_TAIL_STRIKE_FROM_MESH) != every:
        faults.append(f"{len(struck)} tail strikes checked and {len(NO_TAIL_STRIKE_FROM_MESH)} "
                      f"named, of {every} flight models: not twelve and four of sixteen")
    for fault in faults:
        print(f"  FAULT: {fault}")
    return len(faults)


# **Contacts left past the step's limit, by name, and why.** Each is a plan
# item of its own (docs/COMPLETION_PLAN.md); check_damping() fails if one of
# them comes under the limit, so that this list cannot go stale.
PAST_THE_STEP = {
    ("c172p", "TAIL_STRIKE"): "kept by tools/make_c172p.py: at any other damping she does not "
                              "come to rest on three wheels on Courchevel's slope, though her "
                              "tail is feet clear of it from the first step - the plan item "
                              "\"The C172P's rest at Courchevel turns on her tail strike's damping\"",
}


def check_damping():
    """**Every contact of every flight model is within what the step holds**:
    c dt / m_eff under STEP_LIMIT, wheels and airframe alike, read from the
    committed models. Returns the number of faults.

    **The space this walks, stated**: every flight model under
    assets/jsbsim/aircraft, sixteen, and every contact in each, counted
    twice - as JSBSim reads them and as `<contact` appears in the text - so
    that one the parse missed is a fault, not a contact left unchecked."""
    import re
    faults = []
    models = sorted(p.name for p in JSBSIM.iterdir() if p.is_dir())
    walked = written = named_seen = 0
    for model_id in models:
        text = (JSBSIM / model_id / f"{model_id}.xml").read_text()
        figures = step_figures(text)
        walked += len(figures)
        written += len(re.findall(r"<contact\b", text))
        worst = max(figures, key=lambda f: f[2])
        print(f"  {model_id:<13} {len(figures):3d} contacts, the worst {worst[0]} ({worst[1]}) "
              f"at c dt / m_eff {worst[2]:.2f}")
        for name, kind, figure in figures:
            named = PAST_THE_STEP.get((model_id, name))
            if named is not None:
                named_seen += 1
                print(f"  {model_id:<13} {name} at {figure:.2f}, left out: {named}")
                if figure < STEP_LIMIT:
                    faults.append(f"{model_id}'s {name} is under the limit: take it off PAST_THE_STEP")
                continue
            if figure >= STEP_LIMIT:
                faults.append(f"{model_id}'s {name} ({kind}) is at c dt / m_eff {figure:.2f}, "
                              f"past the {STEP_LIMIT} a {1 / STEP_S:.0f} Hz step holds")
    print(f"  {len(models)} flight models, {walked} contacts walked of {written} written")
    if len(models) != 16:
        faults.append(f"{len(models)} flight models walked, not sixteen")
    if walked != written:
        faults.append(f"{walked} contacts walked, of {written} written")
    if named_seen != len(PAST_THE_STEP):
        faults.append(f"{named_seen} of the {len(PAST_THE_STEP)} contacts PAST_THE_STEP names were found")
    for fault in faults:
        print(f"  FAULT: {fault}")
    return len(faults)


if __name__ == "__main__":
    import sys
    if "--damping" in sys.argv:
        sys.exit(1 if check_damping() else 0)
    if "--check" in sys.argv:
        sys.exit(1 if check() else 0)
    for model in sys.argv[1:] or ["737-300", "747-400", "b2", "f22"]:
        got, wheel_z, typical, kept, every = derive(model)
        print(f"=== {model} ===  wheels at z {wheel_z:.1f} in; belly typically "
              f"{typical:.1f} in above them; {kept} of {every} stations are airframe, "
              f"{every - kept} over the undercarriage")
        for name, x, y, z in got:
            print(f"  {name:<16} x {x:8.1f}  y {y:8.1f}  z {z:8.1f}   ({z - wheel_z:+.1f} above the wheels)")
