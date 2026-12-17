#pragma once

// **Where a server read a client's asking for her levers, on its clock**
// (net::Watched::asked_due_on, since protocol 40).
//
// An input is flown from the step due when the server reads it - the steps
// it has flown plus what it owes (net::HeldInputs) - and a server behind real
// time sends each word that many steps short of it. So the server keeps,
// for the newest `WATCH` it read, the step an input read in the same pass
// was due at, and how many steps it had let slip in all by then; each word
// then says that step, less what was let slip since, less the word's own
// step. A client joining on her levers counts her round trip on from there
// (frontend::steps_owed_on_levers), not from the word's step alone: beside
// 40 busy loops, counted from the word's step, her first words were placed
// up to 382 steps off (docs/status/
// 2026-12-18-a-joins-steps-owed-counted-beside-a-loaded-server.md).
//
// **An asking never stamped says 0**, as docs/TRANSPORT.md says: one read and
// not yet stamped - a word sent between the read and its pass's stamp - says
// 0, never the asking before's step against the new asking's number.
//
// Pure arithmetic on what it is handed, so a unit test pins it.

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace glideslope::net {

class AskingRead {
public:
    // **A `WATCH` read**: the asking before's step let go, and its own not
    // known until its pass stamps it.
    void read() {
        stamped_.reset();
        waiting_ = true;
    }
    // **Its pass stamps it**: the step an input read with it is due at,
    // and the steps let slip in all by then. Nothing where none waits.
    void stamp(std::int64_t due, std::int64_t slipped_in_all) {
        if (waiting_) {
            stamped_ = Stamped{due, slipped_in_all};
            waiting_ = false;
        }
    }
    // Whether an asking read waits for its stamp.
    bool waiting() const { return waiting_; }
    // **What a word for step `step` says**, the server having let
    // `slipped_in_all` slip by then: 0 where no asking was stamped; else
    // held to an `i16`.
    std::int16_t said(std::int64_t step, std::int64_t slipped_in_all) const {
        if (!stamped_) {
            return 0;
        }
        const std::int64_t on =
            stamped_->due - (slipped_in_all - stamped_->slipped_in_all) - step;
        return static_cast<std::int16_t>(
            std::clamp<std::int64_t>(on, std::numeric_limits<std::int16_t>::min(),
                                     std::numeric_limits<std::int16_t>::max()));
    }
    // The step stamped, if any, and what was let slip since it.
    std::optional<std::int64_t> due() const {
        return stamped_ ? std::optional<std::int64_t>(stamped_->due) : std::nullopt;
    }
    std::int64_t slipped_since(std::int64_t slipped_in_all) const {
        return stamped_ ? slipped_in_all - stamped_->slipped_in_all : 0;
    }
private:
    struct Stamped {
        std::int64_t due = 0;
        std::int64_t slipped_in_all = 0;
    };
    std::optional<Stamped> stamped_;
    bool waiting_ = false;
};

} // namespace glideslope::net
