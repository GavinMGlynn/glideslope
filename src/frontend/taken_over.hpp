#pragma once

// **What an aircraft taken over is held on, and her STOVL selector as her
// client works it out**, shared by the server and the window client so that
// the two cannot put her selector differently.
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
// back or no law flies her. From the server's law, and from the law as told
// (`LAW_STATE`, which the server sends the client taking her over whenever a
// law flies her): the same answer, said from the same field.
inline double selector_of(const std::optional<bool>& last_asked_hover,
                          bool law_flies_her) {
    return law_flies_her && last_asked_hover.value_or(true) ? 1.0 : 0.0;
}
inline double selector_of(const std::optional<sim::Controller::LawState>& law) {
    return law ? selector_of(law->law.last_asked_hover, true) : 0.0;
}
inline double selector_of(const std::optional<net::LawState>& told) {
    return told ? selector_of(told->last_asked_hover, true) : 0.0;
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
