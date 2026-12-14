#pragma once

// **What an aircraft taken over is held on, and her STOVL selector as her
// client works it out**, shared by the server and the window client: the
// server holds her on her selector as her law says it, and tells her client
// that selector itself (`LAW_STATE`'s selector at the take-back), which the
// client puts its stick at.
//
// Her levers (`WATCH`, frontend::levers_of) do not say her brakes or her STOVL
// mode selector. Until 2026-12-03 the server held her on the player's - the
// aircraft left's - for those, and the client sent its own: a player whose
// stick had the selector on, from an F-35B hovering, converted the
// wing-borne F-35B she took over, and one from a Learjet gave a hovering
// F-35B a conventional selector, so that N, the person's conventional
// selector, did nothing until H had been pressed first.

#include "frontend/held_levers.hpp"
#include "frontend/law_told.hpp"
#include "net/inputs.hpp"
#include "net/state.hpp"
#include "sim/controller.hpp"

#include <optional>

namespace glideslope::frontend {

// **Her selector, as her law says it**: on (1) while a law flies her lift
// system and was last asked to hover - or has not yet been asked, as
// sim::Controller::take_law begins one - and off (0) while it converts her
// back or no law flies her. What the server holds her on at a take-over,
// from the AI's law.
inline double selector_of(const std::optional<bool>& last_asked_hover,
                          bool law_flies_her) {
    return law_flies_her && last_asked_hover.value_or(true) ? 1.0 : 0.0;
}
inline double selector_of(const std::optional<sim::Controller::LawState>& law) {
    return law ? selector_of(law->law.last_asked_hover, true) : 0.0;
}
// **Her selector as the server holds her now**: the one held since a
// take-over in STOVL mode while it is (`selector_at_take_back`), the one her
// client is told (selector_told); else her law's (selector_of). A law too
// heavy to hover asks none, but she is held selected until her selector
// moves, and is in her mode until then.
inline double selector_held(const std::optional<sim::Controller::LawState>& law) {
    if (law && law->selector_at_take_back) {
        return *law->selector_at_take_back;
    }
    return selector_of(law);
}
// **Her selector as her client is told it**: the selector the server holds
// her on in STOVL mode since the take-over (`LAW_STATE`'s
// `selector_at_take_back`, sim::Controller::to_pilot's, held until it
// moves) - not worked out again from her law, which the server has flown a
// step or more on the pilot's side by then: a law too heavy to hover asks
// no hover there, and a selector worked out from it, off, was a move that
// ended the hold and converted her back. Where it is not said, her law's
// (selector_of); and off where no law flies her.
inline double selector_told(const std::optional<net::LawState>& told) {
    if (!told) {
        return 0.0;
    }
    if (told->selector_at_take_back) {
        return *told->selector_at_take_back;
    }
    return selector_of(told->last_asked_hover, true);
}

// **What a client joined under her law flies her on until its first
// input**, both clients alike: the levers the server holds her on
// (`GIVEN_STATE`'s, keep_held), with her brakes and STOVL selector as it
// holds them (since protocol 36), rounded as the wire rounds them - the
// server flies her on the input of the client before until this client's
// first arrives.
inline sim::Controls held_on_law(const net::Watched& levers, double left_brake,
                                 double right_brake, double selector) {
    sim::Controls held = held_as_told(levers);
    held.left_brake = left_brake;
    held.right_brake = right_brake;
    held.stovl = selector;
    return sim::Controls::from_list(net::as_sent(held.as_list()));
}
inline sim::Controls held_on_law(const net::GivenState& given) {
    return held_on_law(given.levers, given.left_brake, given.right_brake, given.selector);
}

// **What the server holds her on from a take-over to her person's first
// input**: her levers as her client is told them (keep_held), her brakes as
// the controller flying her last applied them, and her STOVL selector as her
// law says it (selector_of) - none of them the player's. The rest -
// supercharger, throttle offsets, cooling flaps, reverse - the player's,
// as before. Each as a 16-bit fraction, as an input is sent.
inline sim::Controls
held_at_take_over(const sim::Controls& players, const net::Watched& levers,
                  const sim::Controls& her_applied,
                  const std::optional<sim::Controller::LawState>& law) {
    sim::Controls hers = players;
    keep_held(levers, hers);
    hers.left_brake = her_applied.left_brake;
    hers.right_brake = her_applied.right_brake;
    hers.stovl = selector_of(law);
    return sim::Controls::from_list(net::as_sent(hers.as_list()));
}

} // namespace glideslope::frontend
