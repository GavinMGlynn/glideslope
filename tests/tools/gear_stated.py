"""gear_stated.py - every set of controls a test makes from nothing states its
gear, or starts it as the aircraft started.

`sim::Controls::gear` is 1, down. A test that hands a controller, an
autopilot or an aircraft default controls lowers the gear of every aircraft
whose gear retracts, whatever its start said - and many airborne tests flew
gear-down so without meaning to
(docs/status/2026-12-02-airborne-tests-fly-with-the-gear-the-aircraft-starts-with.md).
So each one states it:

  - **as started**: made by `controls_as_started(aircraft)`
    (tests/unit/as_started.hpp), the gear lever where the aircraft's start put
    it - in the declaration, or assigned whole in the block it is declared in
    (a member: given in its constructor's initialiser list);
  - **up**: `name.gear = 0.0` in the block it is declared in - not in a
    nested block, which may not run - or `controls_with_gear(0.0)`;
  - **down**: `name.gear = 1.0` there, or `controls_with_gear(1.0)` - and its
    file and test (or the helper or struct it is in) are named in MEANT_DOWN
    below, so the tests that mean it down are a list a reader can see;
  - **from elsewhere**: `name.gear = <anything else>` there, a figure the test
    reads or works out;
  - **not flown**: named in NOT_FLOWN below where it is made - its file, its
    test and its name - with its reason: controls that never reach an
    aircraft (mapped from a keyboard or a device, holders for what a
    controller flew, inputs a guard refuses).

The space is every `Controls` a test makes from nothing - a default
declaration, `Controls name;` or `Controls name{};`, a temporary
`Controls{}`, and a `controls_as_started(...)` or `controls_with_gear(...)`
not assigned to one of those - in every C++ source under tests/. Controls
copied from others (`= trimmed`, `= controller.fly()`) are not made from
nothing: what they copy is. Each is in exactly one class; one in none fails, as does an entry in
either list that no longer matches anything. The counts are printed.

**The forms it cannot read fail it**, so that none is passed over unseen:
more than one declared at once (`Controls a, b;`), a designated or braced
initialiser (`Controls{.throttle = 1.0}`), `make_shared<Controls>()` or
`make_unique<Controls>()`, `vector<Controls>(n)`, and a default argument
(`const Controls& c = {}`). Write such a one as a declaration and state its
gear. **What it does not see**: `std::optional<Controls>::emplace()` with no
arguments, a Controls made inside a macro, and one made by a function outside
tests/ (sim::trimmed_controls and its like, which set the gear themselves).

    python3 gear_stated.py <tests directory>
"""
import os
import re
import sys

# The tests and helpers that mean the gear down, airborne or not, each with
# what it is: (file, function) -> why.
MEANT_DOWN = {
    ('unit/test_catalogue.cpp',
     'alight'):
        'alighting on water, started gear down as she lands',
    ('unit/test_catalogue.cpp',
     'take_off'):
        'started on the ground, gear down',
    ('unit/test_checklist.cpp',
     'every_checklist_band_is_one_its_aeroplanes_controls_can_reach'):
        'started on the ground, gear down',
    ('unit/test_controller.cpp',
     'UpTheCoast'):
        'a C172P, whose gear is fixed, started gear down, its controller made before she is started',
    ('unit/test_controller.cpp',
     'a_plan_turned_away_from_and_let_go_is_flown_on_past_every_waypoint_in_order'):
        'a C172P, whose gear is fixed, started gear down, its controller made before she is started',
    ('unit/test_controller.cpp',
     'handing_the_aircraft_between_pilot_and_ai_steps_nothing_in_any_phase'):
        "a C172P, whose gear is fixed, started gear down; the B-2A's phase states hers up",
    ('unit/test_departure.cpp',
     'bounced_with_her_reversers_out_she_gets_her_thrust_back_once_they_are_stowed_and_climbs_away'):
        'on final or landing, gear down as she lands',
    ('unit/test_figures.cpp',
     'the_f35bs_stovl_selector_at_its_edges_is_flown_and_never_throws'):
        'an F-35B standing, to lift off vertically, gear down',
    ('unit/test_flight.cpp',
     'scripted'):
        'a C172P, whose gear is fixed, started gear down',
    ('unit/test_input.cpp',
     'bound_inputs_set_the_controls_they_name_and_the_aircraft_receives_them'):
        'a C172P, whose gear is fixed, started gear down',
    ('unit/test_instructor.cpp',
     'after_the_hand_over_she_flies_the_lesson_herself_and_is_debriefed_on_her_own_flying'):
        'the business jet put back on the threshold: her gear stays down, which the test checks',
    ('unit/test_lesson.cpp',
     'a_capture_is_let_go_when_the_autopilot_modes_are_set_again_even_to_the_same_height'):
        'started on the ground, gear down',
    ('unit/test_lesson.cpp',
     'a_hold_out_of_her_reach_is_given_up_for_her_best_height_where_she_is'):
        'started gear down, as its start states, and held so',
    ('unit/test_lesson.cpp',
     'a_hold_outside_the_circuit_over_raised_ground_is_flown_1000_ft_over_it'):
        'started gear down, as its start states, and held so',
    ('unit/test_lesson.cpp',
     'a_light_aeroplane_lands_on_a_runway_under_900_m_without_going_around'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'a_pilot_taxiing_at_no_more_than_half_throttle_who_hands_over_is_stopped_and_above_it_is_not'):
        'started on the ground, gear down',
    ('unit/test_lesson.cpp',
     'ai_approach_at_a_weight'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'an_approach_unstabilized_every_time_goes_around_twice_and_then_lands'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'arrive'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'circuit_and_departure'):
        'on final or landing, gear down as she lands; the one departing started on the ground, gear down',
    ('unit/test_lesson.cpp',
     'circuit_and_straight_in'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'every_aeroplane_the_ai_lands_taxis_off_the_runway_and_stops_clear_of_it'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'every_landplane_goes_around'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'fly_a_stall'):
        'a stall in the landing configuration, gear and flap down, as her stall was measured',
    ('unit/test_lesson.cpp',
     'fly_the_b2a_approach_by_hand'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'gear_after_take_off'):
        'started on the ground, gear down',
    ('unit/test_lesson.cpp',
     'hard_flare_handed_back'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'no_plan_after_take_off'):
        'started on the ground, gear down',
    ('unit/test_lesson.cpp',
     'second_lands_once_the_first_has_left'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'take_back_on_the_roll'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'the_ai_pilot_notices_a_heavy_b2a_stall_coming_at_the_warning_for_her_weight'):
        'a stall in the landing configuration, gear and flap down, as her stall was measured',
    ('unit/test_lesson.cpp',
     'the_ai_pilot_notices_a_second_stall_after_handing_the_first_back'):
        'a stall in the landing configuration, gear and flap down, as her stall was measured',
    ('unit/test_lesson.cpp',
     'the_ai_pilot_notices_a_stall_coming_and_recovers_from_it'):
        'a stall in the landing configuration, gear and flap down, as her stall was measured',
    ('unit/test_lesson.cpp',
     'the_speed_the_autopilot_raises_for_a_climb_never_passes_the_fastest_she_may_hold'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'two_go_around_together'):
        'on final or landing, gear down as she lands',
    ('unit/test_lesson.cpp',
     'two_going_around_are_sequenced_by_the_callers_clock_not_their_own'):
        'on final or landing, gear down as she lands',
    ('unit/test_levers.cpp',
     'every_aircraft_started_again_after_a_flight_starts_her_flight_controls_as_a_fresh_one_does'):
        'wound up before she is started again: every lever moved from her start, the gear down from up',
    ('unit/test_restore.cpp',
     'phases'):
        'a C172P, whose gear is fixed, started gear down',
    ('unit/test_sound.cpp',
     'every_aircrafts_landing_in_her_flight_model_is_heard_from_the_step_she_touches'):
        'on final or landing, gear down as she lands',
}

# Controls that never reach an aircraft, each where it is made: (file,
# function, the name it is made as, or 'Controls{}' for a temporary) -> why.
NOT_FLOWN = {
    ('tools/interpolation_check.cpp',
     'read_controls',
     'c'):
        'its own Controls, a line read back from a log, not sim::Controls',
    ('unit/test_controller.cpp',
     'a_plan_changed_while_the_ai_flies_moves_no_control_at_the_change_and_is_flown',
     'before'):
        'a holder for what the controller flew',
    ('unit/test_figures.cpp',
     'PilotsHover',
     'pilot'):
        'a holder, filled with her trimmed controls before it is flown',
    ('unit/test_figures.cpp',
     'ConvertedBack',
     'pilot'):
        'a holder, filled with her trimmed controls before it is flown',
    ('unit/test_input.cpp',
     'every_axis_button_and_hat_of_a_virtual_stick_and_throttle_moves_the_controls',
     'controls'):
        "what a device's inputs make of the controls, compared, never flown",
    ('unit/test_instructor.cpp',
     'show',
     'last'):
        "a holder for the step before's controls, compared",
    ('unit/test_learnt.cpp',
     'a_copilots_route_during_a_learnt_landing_replaces_it_with_no_step_in_its_controls',
     'before'):
        'a holder for what the controller flew',
    ('unit/test_learnt.cpp',
     'a_learnt_landing_handed_another_aircraft_is_refused_and_the_pilot_keeps_her',
     'pilot'):
        'handed to an aircraft never started, which the landing refuses',
    ('unit/test_learnt.cpp',
     'an_aeroplane_taken_back_from_the_learnt_landing_moves_no_control_more_than_a_hand_in_a_step',
     'before'):
        'a holder for what the controller flew',
    ('unit/test_lesson.cpp',
     'demonstrate_with_the_instructor',
     'last'):
        "a holder for the step before's controls, compared",
    ('unit/test_lesson.cpp',
     'the_figures_the_server_and_client_tell_their_controllers_give_every_aircraft_how_she_takes_off',
     'Controls{}'):
        'a controller told her figures, never flown',
    ('unit/test_lesson.cpp',
     'the_flares_incidence_limit_is_the_approachs_and_a_pilots_flare_does_not_move_it',
     'last'):
        'a holder for what the lander flew',
    ('unit/test_levers.cpp',
     'a_binding_moves_every_lever_the_controls_have',
     'c'):
        "a device's levers, never flown",
    ('unit/test_levers.cpp',
     'a_binding_moves_every_lever_the_controls_have',
     'r'):
        "a device's levers, never flown",
    ('unit/test_levers.cpp',
     'a_binding_moves_every_lever_the_controls_have',
     's'):
        "a device's levers, never flown",
    ('unit/test_levers.cpp',
     'after',
     'c'):
        "a keyboard's levers, never flown",
    ('unit/test_levers.cpp',
     'the_keyboard_moves_every_lever_it_names_and_leaves_it_where_it_is_put',
     'c'):
        "a keyboard's levers, never flown",
    ('unit/test_levers.cpp',
     'the_keyboard_selects_stovl_mode_with_h_and_conventional_flight_with_n',
     'c'):
        "a keyboard's levers, never flown",
    ('unit/test_levers.cpp',
     'the_keyboard_sets_the_flaps_a_notch_a_press_to_exactly_full_and_back_up',
     'c'):
        "a keyboard's levers, never flown",
    ('unit/test_prediction.cpp',
     'every_input_a_prediction_is_given_not_finite_trips_its_guard_and_is_named',
     'Controls{}'):
        'inputs the guard refuses, never flown',
    ('unit/test_prediction.cpp',
     'every_input_a_prediction_is_given_not_finite_trips_its_guard_and_is_named',
     'held'):
        'inputs the guard refuses, never flown',
    ('unit/test_prediction.cpp',
     'fly_a_long_frame',
     'applied_controls'):
        'holders, filled from flying(), which states its gear',
    ('unit/test_prediction.cpp',
     'fly_a_long_frame',
     'controls'):
        'holders, filled from flying(), which states its gear',
    ('unit/test_prediction.cpp',
     'fly_a_long_frame',
     'stick'):
        'holders, filled from flying(), which states its gear',
    ('unit/test_prediction.cpp',
     'take_over_flown_with',
     'controls'):
        'holders for an input sent, filled from the stick or her levers, which state theirs',
    ('unit/test_prediction.cpp',
     'take_over_flown_with',
     'applied_controls'):
        'a holder for the input the server applies, filled from one sent',
    ('unit/test_prediction.cpp',
     'fly_paced',
     'controls'):
        'a holder for an input sent, filled from flying()',
}

DECLARED = re.compile(r"\bControls\s+([A-Za-z_]\w*)\s*(?:;|\{\s*\}\s*;|=\s*\{\s*\}\s*;)")
TEMPORARY = re.compile(r"(?<![<\w])(?:\w+::)*Controls\s*(?:\{\s*\}|\(\s*\))")
HELPER = re.compile(r"\bcontrols_as_started\s*\(")
WITH_GEAR = re.compile(r"\bcontrols_with_gear\s*\(\s*([^()]*?)\s*\)")
TEST = re.compile(r"^GLIDESLOPE_TEST\(\s*(\w+)\s*\)", re.M)
TOP_FUNCTION = re.compile(r"^(?!struct |class |namespace |using |return )[A-Za-z][^;{}()=]*?\b(\w+)\s*\(", re.M)
TOP_STRUCT = re.compile(r"^(?:struct|class)\s+(\w+)", re.M)
# The forms this check cannot read, each failing it.
NOT_READ = re.compile(
    r"\bControls\s+\w+\s*(?:\{[^}]*\})?\s*,\s*\w+"            # Controls a, b;
    r"|(?<![<\w])(?:\w+::)*Controls\s*(?:\w+\s*)?\{\s*[^\s}]"     # Controls{.x = 1}, Controls c{x}
    r"|\bmake_(?:shared|unique)\s*<\s*(?:\w+::)*Controls\s*>"     # make_shared<Controls>
    r"|\bvector\s*<\s*(?:\w+::)*Controls\s*>\s*(?:\w+\s*)?\(\s*\w+\s*\)"  # vector<Controls>(n)
    r"|\bControls\s*&?\s*\w+\s*=\s*\{\s*\}\s*[,)]")              # default argument = {}


def blank(text):
    """Comments and string and character literals as spaces, newlines kept,
    so that nothing in them is read as code."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif text.startswith('R"', i):
            m = re.match(r'R"([^(]*)\(', text[i:])
            end = text.find(")" + m.group(1) + '"', i)
            j = end + len(m.group(1)) + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif c in "\"'" and not (c == "'" and i > 0 and text[i - 1].isalnum()):
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == "\\" else 1
            out.append(" " * (j + 1 - i))
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def depths(code):
    """The brace depth before each character."""
    d, result = 0, []
    for c in code:
        result.append(d)
        if c == "{":
            d += 1
        elif c == "}":
            d -= 1
    return result


def scope_end(code, depth, start):
    """Where the block holding `start` closes."""
    d = depth[start]
    for i in range(start, len(code)):
        if code[i] == "}" and depth[i] == d:
            return i
    return len(code)


def enclosing(code, depth, at):
    """The top-level function or struct - a test, or a helper - that `at` is
    in: the last one begun at the left margin before it."""
    name, where = "<file>", -1
    for pattern in (TEST, TOP_FUNCTION, TOP_STRUCT):
        for m in pattern.finditer(code, 0, at):
            if depth[m.start()] <= 1 and m.start() >= where:
                name, where = m.group(1), m.start()
    return name


def stated(code, depth, start, name):
    """The gear a declared `name` is given in the block it is declared in -
    its lever set, or the whole of it made by a helper - or None. A statement
    in a block nested in that one is not counted: it may not run."""
    end = scope_end(code, depth, start)
    n = re.escape(name)
    same = lambda m: depth[start + m.start()] == depth[start]
    for m in re.finditer(r"\b" + n + r"\s*\.\s*gear\s*=(?!=)\s*([^;]+);", code[start:end]):
        if same(m):
            return m.group(1).strip()
    # Assigned, or - a member - given in its constructor's initialiser list.
    for m in re.finditer(r"\b" + n + r"\s*(?:=|\()\s*(?:\w+::)*controls_as_started\s*\(",
                         code[start:end]):
        if same(m):
            return "as started"
    for m in re.finditer(r"\b" + n + r"\s*=\s*(?:\w+::)*controls_with_gear\s*\(\s*([^()]*?)\s*\)",
                         code[start:end]):
        if same(m):
            return m.group(1)
    return None


def survey(root):
    found = []
    for directory, _, files in os.walk(root):
        for f in sorted(files):
            if not f.endswith((".cpp", ".hpp")) or f == "as_started.hpp":
                continue
            path = os.path.join(directory, f)
            rel = os.path.relpath(path, root).replace(os.sep, "/")
            code = blank(open(path, encoding="utf-8").read())
            depth = depths(code)
            line = lambda at: code.count("\n", 0, at) + 1
            for m in NOT_READ.finditer(code):
                # A struct of that name defined, or a function declared at
                # the left margin returning one, makes none.
                if depth[m.start()] == 0 or re.search(r"\b(?:struct|class)\s+$", code[:m.start()][-20:]):
                    continue
                found.append((rel, line(m.start()), enclosing(code, depth, m.start()),
                              "a form this check cannot read", "not read"))
            declared = set()
            for m in DECLARED.finditer(code):
                declared.add(m.group(1))
                gear = stated(code, depth, m.start(), m.group(1))
                found.append((rel, line(m.start()), enclosing(code, depth, m.start()),
                              m.group(1), gear))
            # A helper assigned whole to a default declaration states that
            # declaration's gear, counted with it: not a second one.
            def assigned(at):
                text = code[max(0, at - 120):at]
                before = re.search(r"\b(\w+)\s*(?:=|\()\s*(?:\w+::)*$", text)
                made_here = re.search(r"\bControls\s+\w+\s*=\s*(?:\w+::)*$", text)
                return before is not None and made_here is None and before.group(1) in declared
            for m in TEMPORARY.finditer(code):
                found.append((rel, line(m.start()), enclosing(code, depth, m.start()),
                              "Controls{}", None))
            for m in HELPER.finditer(code):
                if assigned(m.start()):
                    continue
                found.append((rel, line(m.start()), enclosing(code, depth, m.start()),
                              "as started", "as started"))
            for m in WITH_GEAR.finditer(code):
                if assigned(m.start()):
                    continue
                found.append((rel, line(m.start()), enclosing(code, depth, m.start()),
                              "controls_with_gear", m.group(1)))
    return found


def classify(entry):
    rel, _, function, name, gear = entry
    if gear == "not read":
        return None
    if gear == "as started":
        return "as started"
    if (rel, function, name) in NOT_FLOWN:
        return "not flown"
    if gear is None:
        return None
    if re.fullmatch(r"0(\.0*)?", gear):
        return "up"
    if re.fullmatch(r"1(\.0*)?", gear):
        return "down" if (rel, function) in MEANT_DOWN else None
    return "from elsewhere"


def main():
    found = survey(sys.argv[1])
    classes = {}
    unstated = []
    for entry in found:
        c = classify(entry)
        if c is None:
            unstated.append(entry)
        else:
            classes.setdefault(c, []).append(entry)
    for rel, line, function, name, gear in unstated:
        why = ("a form this check cannot read" if gear == "not read"
               else "gear down, its file and test not in MEANT_DOWN" if gear else "gear unstated")
        print(f"{rel}:{line}: {function}: {name}: {why}")
    down_functions = {(e[0], e[2]) for e in classes.get("down", [])}
    stale = sorted(set(MEANT_DOWN) - down_functions)
    for f in stale:
        print(f"MEANT_DOWN names {f}, which states no gear down")
    flown_functions = {(e[0], e[2], e[3]) for e in classes.get("not flown", [])}
    stale_nf = sorted(set(NOT_FLOWN) - flown_functions)
    for f in stale_nf:
        print(f"NOT_FLOWN names {f}, which is not made there")
    total = len(found)
    counted = sum(len(v) for v in classes.values()) + len(unstated)
    print(f"{total} controls made from nothing by the tests: "
          + ", ".join(f"{len(classes.get(c, []))} {c}" for c in
                      ("as started", "up", "down", "from elsewhere", "not flown"))
          + f", {len(unstated)} unstated")
    print(f"the tests that mean it down ({len(down_functions)}): "
          + ", ".join(f"{f} {t}" for f, t in sorted(down_functions)))
    if unstated or stale or stale_nf or counted != total:
        sys.exit(1)


if __name__ == "__main__":
    main()
