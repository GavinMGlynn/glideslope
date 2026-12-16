#pragma once

// **The steps flown here and the server's, counted where the clocks'
// difference had settled** - glideslope_cli's "paced in steps", the check
// that a predicting client flies as many steps as the server
// (server_paced_prediction.cmake, server_impaired.cmake).
//
// A word compared is placed at the server's step less the clocks' difference
// it was flown under, so between two words this client's steps less the
// server's are the difference's move between them, with its sign turned. A
// pace that is right leaves it where it is; one that is wrong moves it a few
// steps a second, run after run, and that is what the count shows. Moved
// for any other reason, it says nothing of the pace.
//
// **Counted in runs**, from the first word compared to the last, and summed.
// A run ends at a machine's stall (frontend::MachineStalls: its catching up
// and the words after it), at a prediction begun again (its steps numbered
// afresh), and at any word whose clocks' difference has not settled; the
// next begins at the first word outside a stall's that has.
//
// **Settled** (`settled`): the prediction has heard enough words to know the
// difference (sim::offset_settled), and the least of the window's newest
// `sim::pace_window` samples and the least of its oldest as many are both
// within `settled_within` steps of the difference held. Rising - a server
// still catching up, its samples climbing - the held difference is the least
// of the window and lags it by the climb across the window, which the newest
// samples show. Falling, it is lowered once ten samples are below it and
// follows them closely, but the oldest samples stand above it by the fall.
// Until 2026-12-16 a run began at the first word after a stall's 60, and a
// starved macOS runner's server was still catching up then: the difference
// rose 357 to 378 and fell back to 368 across the run counted, which said
// "570 flown here while the server flew 590" (nightly 49522563588).
//
// **Why four steps**: through 60 ms of jitter a steady difference's samples
// scatter over ten steps, and the least of ten of them is within two or
// three of the least of fifty; that night's samples replayed, four broke the
// steady runs less often than three, and the catch-up - climbing 20 steps
// and more across a window - was never inside it. A move slower than
// four steps across a window (sim::offset_window, two seconds) is 2% of the
// server's pace, and is counted: over the runs counted it is more than the
// check's step in a hundred allows, so a wrong pace still fails. One faster
// is never counted, and so **the steps left out are held to a floor**.
//
// **The floor** (`within_the_floor`): of the server's steps between words
// compared outside a stall's, those left out more than `settling_words`
// after a stall's window or a prediction begun (or begun again) may be at
// most a quarter. A client paced wrong by more than 2% is left out
// throughout, and refused. **Why the settling apart, and why 200 words**:
// that night's run was still settling 140 words after its stall's window,
// its samples falling from 398 to 368; its pace loop's time constant is two
// seconds (sim::Pacing) and the window two more, so eight seconds - 200
// words - is the window and three time constants. Counted against the floor,
// the built catch-ups that outlast the stall's window would leave 30% to 42%
// out (the unit test), and a floor of a quarter or less would refuse the very
// catch-up this counting is to forgive. **Why a quarter**: a built jump of 40
// steps with no stall to forgive it leaves 11% out beyond the settling; the
// most seen on a run here is 187 of 2,868 steps (7%, server_paced_prediction
// held up unevenly, 2026-12-16); a client 3% slow throughout leaves 39% out
// and is refused by it alone - its steps counted are within the allowance.
//
// Presentation-free: arithmetic on steps, for glideslope_cli.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

namespace glideslope::frontend {

class StepsCounted {
public:
    static constexpr std::int64_t settled_within = 4;
    static constexpr std::size_t settling_words = 200;

    // **Whether the clocks' difference has settled**: the prediction's
    // `known` (sim::Prediction::settled), the difference `held`, and the
    // least of the window's newest and oldest samples, within `within`.
    static bool settled(bool known, std::optional<std::int64_t> held,
                        std::optional<std::int64_t> newest, std::optional<std::int64_t> oldest,
                        std::int64_t within = settled_within) {
        return known && held && newest && oldest && std::llabs(*newest - *held) <= within &&
               std::llabs(*oldest - *held) <= within;
    }

    // **The floor**: the steps left out after the settling at most a
    // quarter of the server's, counted and left out.
    static bool within_the_floor(std::uint64_t there, std::uint64_t unsettled,
                                 std::uint64_t settling) {
        return there > 0 && 4 * (unsettled - settling) <= there + unsettled;
    }

    // **A word compared**, at step `here` of this client's and `there` of
    // the server's: whether it is across a machine's stall, and whether the
    // difference had settled.
    void word(std::uint64_t here, std::uint64_t there, bool across, bool settled) {
        seen_ = true;
        if (across) {
            end();
            since_ = 0;
        } else if (!settled) {
            end();
            if (last_there_ && there > *last_there_) {
                unsettled_ += there - *last_there_;
                settling_ += since_ < settling_words ? there - *last_there_ : 0;
            }
        } else {
            if (!first_) {
                first_ = std::make_pair(here, there);
            }
            last_ = std::make_pair(here, there);
        }
        since_ += across ? 0 : 1;
        last_there_ = there;
    }

    // **The run ended** - a prediction begun again, which numbers its steps
    // afresh: summed, and the next counted from its first settled word.
    void ended() {
        end();
        since_ = 0;
        last_there_.reset();
    }

    // Everything forgotten (a new aircraft's prediction from the start).
    void clear() { *this = StepsCounted{}; }

    // **The steps counted**, here and the server's, the run still going
    // included.
    std::pair<std::uint64_t, std::uint64_t> counted() const {
        std::pair<std::uint64_t, std::uint64_t> sum = sum_;
        add_run(sum);
        return sum;
    }
    // The server's steps between words compared that had not settled, and
    // of them those within `settling_words` of a stall's window or a
    // prediction begun.
    std::uint64_t unsettled() const { return unsettled_; }
    std::uint64_t settling() const { return settling_; }
    bool within_the_floor() const {
        return within_the_floor(counted().second, unsettled_, settling_);
    }
    // Whether a word has been compared yet, counted or not.
    bool any() const { return seen_; }

private:
    void add_run(std::pair<std::uint64_t, std::uint64_t>& sum) const {
        if (first_ && last_) {
            sum.first += last_->first - first_->first;
            sum.second += last_->second - first_->second;
        }
    }
    void end() {
        add_run(sum_);
        first_.reset();
        last_.reset();
    }

    std::optional<std::pair<std::uint64_t, std::uint64_t>> first_;
    std::optional<std::pair<std::uint64_t, std::uint64_t>> last_;
    std::pair<std::uint64_t, std::uint64_t> sum_{0, 0};
    std::optional<std::uint64_t> last_there_;
    std::uint64_t unsettled_ = 0;
    std::uint64_t settling_ = 0;
    // Words outside a stall's since its window or the prediction began.
    std::size_t since_ = 0;
    bool seen_ = false;
};

} // namespace glideslope::frontend
