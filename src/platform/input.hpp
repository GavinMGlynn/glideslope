#pragma once

// Flight controllers - joysticks, yokes, HOTAS throttles - to the aircraft's
// controls.
//
// Two halves, so that each can be tested alone: Joysticks reads every device
// SDL can see into plain DeviceStates, and ControlMapper turns DeviceStates into
// sim::Controls by bindings read from data (assets/input/bindings.txt).

#include "sim/aircraft.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace glideslope::platform {

struct InputError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// What kind of flight controller SDL says a device is. Sticks and yokes, and
// anything SDL cannot name, are flight_stick.
enum class DeviceKind { flight_stick, throttle };

enum class Control {
    aileron,
    elevator,
    rudder,
    pitch_trim,
    throttle,
    mixture,
    // The rpm lever of a constant-speed propeller, and the pitch lever of a
    // two-pitch one: 0 its lowest rpm or coarse pitch, 1 its highest or fine.
    propeller,
    flaps,
    left_brake,
    right_brake,
    brakes, // both
    // The speedbrake lever: 0 stowed, 1 fully out. An aircraft without
    // speedbrakes ignores it.
    speedbrake,
    // The landing gear's lever: 1 down, 0 up. Fixed gear ignores it.
    gear,
    // The STOVL mode selector (sim::Controls::stovl): 1 STOVL mode, 0
    // conventional flight. An aircraft without a lift system ignores it.
    stovl,
    // The thrust reverse levers (sim::Controls::reverse): 0 stowed, 0.1 idle
    // reverse, 1 maximum reverse; deployed only with the weight on the
    // wheels. An aircraft without reversers ignores it.
    reverse,
};

enum class Source { axis, button, hat };

// `select`, the keyboard's alone: one key sets its control to 0 and the
// other to 1, as a switch is thrown. `toggle`, the keyboard's too: one key
// throws its control to the other of 0 and 1 at each press.
enum class Mode { centred, lever, hold, step, select, toggle };

// SDL's hat directions, as bits.
enum HatDirection : std::uint8_t {
    hat_up = 1,
    hat_right = 2,
    hat_down = 4,
    hat_left = 8
};

struct Binding {
    DeviceKind device = DeviceKind::flight_stick;
    Source source = Source::axis;
    int index = 0;
    std::uint8_t hat_direction = 0;
    Control control = Control::aileron;
    Mode mode = Mode::centred;
    double amount = 1.0; // the scale for an axis, the step for a press
};

// Parses a bindings file. Throws InputError naming the line of anything it
// cannot read.
std::vector<Binding> parse_bindings(std::string_view text);

struct DeviceState {
    DeviceKind kind = DeviceKind::flight_stick;
    std::string name;
    std::vector<double> axes; // -1 .. 1
    std::vector<bool> buttons;
    std::vector<std::uint8_t> hats; // HatDirection bits
};

class ControlMapper {
public:
    explicit ControlMapper(std::vector<Binding> bindings);

    // Applies the devices to `controls`. An axis sets its control when it moves,
    // and when first read - not every call, so a lever left alone does not undo
    // what a button did to the same control. A button bound to hold holds its
    // control at 1 and lets it back to 0 when released; a press - of a button,
    // or a hat into a direction - steps its control once. Devices are told
    // apart by their place in `devices`, which should not change from one call
    // to the next.
    void apply(const std::vector<DeviceState>& devices, sim::Controls& controls);

    // The inputs of `device` that no binding reaches: "axis 9", "button 17",
    // "hat 0 up".
    std::vector<std::string> unbound(const DeviceState& device) const;

private:
    std::vector<Binding> bindings_;
    std::vector<DeviceState> previous_;
};

// **The keyboard, beside any flight controller.** The arrows fly it, Z and X
// work the rudder, Page Up and Page Down the throttle, the comma and full
// stop the mixture, the square brackets the propeller, and the semicolon and
// apostrophe the speedbrake lever, in and out; the slash raises the reverse
// lever and the backslash stows it - X-Plane's thrust reverse key is the
// slash, shifted; B holds the brakes; H selects
// STOVL mode and N conventional flight, in a lift-system aeroplane (the
// F-35B: sim/controller.hpp), where the up and down arrows then ask her for
// height. **G puts the landing gear down, and up again**, a press each.
// **F lowers
// the flaps a notch and R raises them one**, a third of their travel a press
// as a stick's flap buttons do (assets/input/bindings.txt): the landing flap
// is three presses, and exactly full, which is what the learnt landing's gate
// asks for.
//
// A key moves its control while held and lets it go when released, so a stick
// left alone is not overridden every frame. **The levers hold where they are
// left**, as the throttle does: a mixture that sprang back to rich the moment
// the key came up would be no use for leaning. An aeroplane with no propeller
// lever, no mixture, no speedbrakes or no reversers ignores them.
//
// It is given the key state rather than asking for it, so that it can be
// worked without a window - which is how it is tested.
class KeyboardControls {
public:
    // `keys` is SDL's keyboard state, indexed by scancode, of `count` entries.
    void apply(sim::Controls& controls, double seconds, const bool* keys,
               int count);

private:
    // Whether each `centred` pair of keyboard_bindings() was held last call,
    // in its order; and whether the held key was.
    std::array<bool, 3> centred_held_{};
    bool brakes_ = false;
    bool flaps_down_ = false;
    bool flaps_up_ = false;
    bool gear_ = false;
};

// **The keys the keyboard flies with, as a table**, which KeyboardControls
// works from and the help on screen lists, so the two cannot disagree. A
// `centred` pair moves its control to -0.5 (`less`) or +0.5 (`more`) while
// held; a `lever` pair moves it down or up at half its travel a second; a
// `step` pair (the flaps) moves it a notch, a third, at each press; a `hold`
// key (`more` alone) holds it at 1; a `select` pair sets it to 0 (`less`) or
// 1 (`more`) at a press; a `toggle` key (`more` alone) throws it to the other. Scancodes are SDL's.
struct KeyboardBinding {
    Control control = Control::aileron;
    Mode mode = Mode::centred;
    int less = 0; // none for `hold` and `toggle`
    int more = 0;
    const char* less_name = ""; // as the help spells it: the font's capitals
    const char* more_name = "";
};
const std::vector<KeyboardBinding>& keyboard_bindings();

// **The client's own keys**, which fly nothing: what each does, for the help.
// The client's event loop asks for these by name (`command_key`).
struct CommandKey {
    int scancode = 0;
    const char* name = ""; // as the help spells it
    const char* does = "";
};
enum class Command {
    help,
    swap_pilot,
    learnt_landing,
    next_model,
    copilot,
    take_over,
    ride_next,
    view,
    lessons,
    next_lesson,
    fly_lesson
};
const CommandKey& command_key(Command command);
const std::vector<std::pair<Command, CommandKey>>& command_keys();

// **What works every control, for the help on screen**: the client's keys,
// the keyboard's, and every binding in `bindings` (the bindings file, read as
// the client reads it) - under each kind of device, a line for each control
// with every input bound to it, in the order the file binds them. In the
// font's capitals and punctuation.
std::vector<std::string> controls_help(const std::vector<Binding>& bindings);
// How `controls_help` names one binding's input: "AXIS 3", "BUTTON 0 HELD",
// "BUTTON 5 +0.1", "HAT 0 LEFT -0.1".
std::string help_name(const Binding& binding);
// How `controls_help` names a control: "PITCH TRIM".
std::string help_name(Control control);
// The heading `controls_help` puts a device's lines under: "STICK", "THROTTLE".
std::string help_name(DeviceKind device);

// Every flight controller SDL can see, opened as they appear. Needs SDL's
// joystick subsystem.
class Joysticks {
public:
    Joysticks();
    ~Joysticks();
    Joysticks(const Joysticks&) = delete;
    Joysticks& operator=(const Joysticks&) = delete;

    // The state of every device now connected, in the order SDL lists them.
    std::vector<DeviceState> read();

private:
    struct Open;
    std::map<std::uint32_t, std::unique_ptr<Open>> open_;
};

} // namespace glideslope::platform
