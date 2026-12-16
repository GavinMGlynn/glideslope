#include "harness.hpp"

#include "frontend/after_a_slip.hpp"
#include "frontend/machine_stalls.hpp"
#include "frontend/own_words.hpp"
#include "frontend/steps_counted.hpp"
#include "sim/clock_difference.hpp"

#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>

using glideslope::frontend::AfterASlip;
using glideslope::frontend::MachineStalls;
using glideslope::test::check;

// **A frame is a machine's stall only when the machine took most of it, and
// a quarter of a second or more** (frontend::MachineStalls): every case of
// the two - short or long, the client's own or the machine's - and none
// before the session's clock is known.
GLIDESLOPE_TEST(a_frame_is_a_machines_stall_only_when_the_machine_took_most_of_it_and_a_quarter_second_or_more) {
    struct Case {
        double between_s, own_s;
        bool clock_known, stall;
    };
    const Case cases[] = {
        {0.016, 0.016, true, false}, // an ordinary frame
        {0.2, 0.0, true, false},     // the machine's, but shorter than 0.25 s
        {0.25, 0.0, true, true},     // the machine's, 0.25 s
        {3.5, 0.7, true, true},      // a held frame inside a machine's stall
        {3.5, 3.4, true, false},     // a busy wait of its own
        {0.8, 0.5, true, false},     // the machine's 0.3 s, but not most of it
        {3.5, 0.0, false, false},    // before the session's clock is known
    };
    std::size_t covered = 0;
    for (const Case& c : cases) {
        MachineStalls stalls;
        stalls.frame(10.0, c.between_s, c.own_s,
                     c.clock_known ? std::optional<double>(5.0) : std::nullopt);
        check(stalls.stalls().size() == (c.stall ? 1u : 0u),
              "a frame of " + std::to_string(c.between_s) + " s, " + std::to_string(c.own_s) +
                  " s its own, is " + (c.stall ? "" : "not ") + "a stall");
        ++covered;
    }
    check(covered == 7, "all seven cases covered");
}

// **Each stall keeps its own window**: a second stall inside the first's 60
// words opens its own; a word in both is counted and judged by each, and
// counted apart once; the first's window closes at its own 60th word and the
// second's runs on to its own. A word over a metre is the last over in each
// window it falls in.
GLIDESLOPE_TEST(overlapping_machine_stalls_each_keep_their_own_window_and_a_word_in_both_is_counted_apart_once) {
    MachineStalls stalls;
    // Stall 1: the session at 10 s at the frame after it. Words every 0.04 s.
    stalls.frame(20.0, 3.0, 0.0, 10.0);
    double about = 9.0;
    // Ten words of its catching up.
    for (int i = 0; i < 10; ++i, about += 0.04) {
        check(stalls.word(about), "a word of the catching up is across");
        stalls.compared(0.1);
    }
    about = 10.0;
    // Twenty words after.
    for (int i = 0; i < 20; ++i, about += 0.04) {
        check(stalls.word(about), "a word after the first stall is across");
        stalls.compared(0.1);
    }
    // Stall 2, its session clock where the words now are.
    stalls.frame(25.0, 1.0, 0.0, about);
    // Forty words more: the first's window closes at its 60th word; every one
    // is in the second's.
    for (int i = 0; i < 40; ++i, about += 0.04) {
        check(stalls.word(about), "a word in the second's window is across");
        stalls.compared(i == 5 ? 2.0 : 0.1);
    }
    const auto& s = stalls.stalls();
    check(s.size() == 2, "two stalls");
    check(s[0].words == 60, "the first counted its own 60 words after");
    check(s[1].words == 40, "the second counted the 40 heard since it");
    check(s[0].over_until_word == 26 && s[1].over_until_word == 6,
          "the word over a metre is the 26th after the first and the 6th after the second");
    check(stalls.apart_compared() == 70, "70 words, each counted apart once");
    // Twenty more close the second's window; then a word is not across.
    for (int i = 0; i < 20; ++i, about += 0.04) {
        check(stalls.word(about), "the second's window runs on");
        stalls.compared(0.1);
    }
    check(!stalls.word(about), "a word after both windows is not across");
    check(s[1].words == 60, "the second counted its own 60");
}

// **A word placed two steps or more off sees a slip,
// and it and the sixty after it are counted apart** (frontend::AfterASlip):
// every placing from none to forty steps off, each on its
// own side; the window's length, begun again by a slip seen inside it; and
// the worst on each side.
GLIDESLOPE_TEST(a_word_placed_two_steps_or_more_off_sees_a_slip_and_the_sixty_after_it_are_counted_apart) {
    std::size_t covered = 0;
    for (std::int64_t off = 0; off <= 40; ++off) {
        AfterASlip one;
        one.compared(off, 1.0);
        const bool seen = off >= 2;
        check(one.slips() == (seen ? 1u : 0u) && one.after() == (seen ? 1u : 0u) &&
                  one.rest() == (seen ? 0u : 1u),
              "placed " + std::to_string(off) + " steps off, it " +
                  (seen ? "sees" : "does not see") + " a slip");
        ++covered;
    }
    check(covered == 41, "all 41 placings from none to 40 steps off covered");
    static_assert(AfterASlip::words_after == 60, "the figure's 50 words and the pace's 10");

    AfterASlip words;
    words.compared(0, 0.5);
    words.compared(10, 12.0);
    for (int i = 0; i < 30; ++i) {
        words.compared(0, i == 7 ? 3.0 : 0.1);
    }
    words.compared(3, 3.5); // seen again inside the window: begun again
    for (int i = 0; i < 60; ++i) {
        words.compared(1, 0.2);
    }
    check(words.slips() == 1, "one slip: the second seen inside the first's window");
    check(words.after() == 92 && words.longest() == 92,
          "the word that saw it, 30 after, the second and its 60 after: 92 counted apart");
    words.compared(0, 1.4);
    check(words.rest() == 2 && words.worst_rest_m() == 1.4, "after the window, the rest again");
    words.compared(2, 2.0);
    check(words.slips() == 2 && words.longest() == 92, "a slip seen after it is a second");
    check(words.most_off() == 10 && words.worst_after_m() == 12.0, "at most 10 off, 12 m");
    check(words.said().find("after a slip: 2 seen, 93 updates") == 0, "said as a test reads it");

    // A correction once joined is counted with them while their words come,
    // and not otherwise.
    check(words.corrected(25.0, true), "a correction inside a slip's window is counted apart");
    check(words.corrections() == 1 && words.snapped() == 1 && words.worst_correction_m() == 25.0,
          "one, 25 m, too large to hide");
    AfterASlip none;
    check(!none.corrected(25.0, true) && none.corrections() == 0 && none.snapped() == 0,
          "a correction with no slip seen is the rest's");

    // The clocks' difference moving: by every amount from 3 steps down to 3
    // up, a slip seen from two either way, none on the first figure or after
    // a prediction let go of.
    std::size_t moves = 0;
    for (std::int64_t by = -3; by <= 3; ++by) {
        AfterASlip f;
        f.figure(433);
        f.figure(433 + by);
        const bool seen = by >= 2 || by <= -2;
        check(f.slips() == (seen ? 1u : 0u),
              "the difference moved " + std::to_string(by) + ": " + (seen ? "" : "no ") + "slip");
        check(f.corrected(22.0, true) == seen, "and the correction after it counted apart if so");
        ++moves;
    }
    check(moves == 7, "all seven moves from -3 to 3 covered");
    AfterASlip begun;
    begun.figure(433);
    begun.figure(std::nullopt);
    begun.figure(400);
    check(begun.slips() == 0 && begun.most_moved() == 0, "a prediction begun again moves nothing");
}

// **The samples fall by the whole slip at once, whatever the figure does**
// (frontend::AfterASlip::sampled): a slip of 20 steps, the samples after it
// climbing a step every two words as the pace steers back, falls 20 from the
// ten before to the ten after - every place the slip can fall among the
// samples, all 21 of them; the figure, lowered once ten are below it, moves
// 15 at once (CI's Windows moved 14, run 46336898804). None is taken before
// the figure is settled, or after a prediction let go of, which clears them.
GLIDESLOPE_TEST(a_slip_drops_the_clocks_difference_samples_by_the_whole_slip_though_the_figure_moves_less) {
    std::size_t covered = 0;
    for (std::size_t at = 0; at <= 2 * AfterASlip::drop_words; ++at) {
        AfterASlip slip;
        glideslope::sim::ClockDifference figure;
        std::int64_t climbed = 0;
        for (std::size_t word = 0; word < 60 + at + 30; ++word) {
            const bool after = word >= 60 + at;
            if (after && (word - 60 - at) % 2 == 1) {
                ++climbed;
            }
            const std::int64_t sample = after ? 433 - 20 + climbed : 433;
            figure.hear(sample);
            slip.sampled(sample);
            slip.figure(figure.size() >= glideslope::sim::offset_settled ? figure.value()
                                                                         : std::nullopt);
        }
        const bool fell_whole = slip.most_dropped() == 20;
        const bool moved_less = slip.most_moved() < 20 && slip.most_moved() >= 2;
        check(fell_whole,
              "the slip at word " + std::to_string(60 + at) + ": the samples fell 20, not " +
                  std::to_string(slip.most_dropped()));
        check(moved_less,
              "and the figure moved less at once, " + std::to_string(slip.most_moved()));
        covered += fell_whole && moved_less ? 1 : 0;
    }
    check(covered == 2 * AfterASlip::drop_words + 1,
          "at every one of the 21 places, the samples fell 20 and the figure less: " +
              std::to_string(covered));

    AfterASlip said;
    said.figure(433);
    for (int i = 0; i < 10; ++i) {
        said.sampled(433);
    }
    for (int i = 0; i < 10; ++i) {
        said.sampled(413);
    }
    check(said.said().find("moved at most 0 steps at once and its samples 20,") !=
              std::string::npos,
          "said as a test reads it");

    AfterASlip unsettled;
    for (int i = 0; i < 20; ++i) {
        unsettled.sampled(i < 10 ? 433 : 413);
    }
    check(unsettled.most_dropped() == 0, "no sample taken before the figure is settled");
    AfterASlip let_go;
    let_go.figure(433);
    for (int i = 0; i < 10; ++i) {
        let_go.sampled(433);
    }
    let_go.figure(std::nullopt);
    let_go.figure(413);
    for (int i = 0; i < 10; ++i) {
        let_go.sampled(413);
    }
    check(let_go.most_dropped() == 0, "a prediction let go of clears what it sampled");
}

// **A word older than one already put right from is never put right from**
// (frontend::OwnWords): after a server's slip the clocks' difference moves
// down, and a newer word is placed at an earlier step than an older one
// still held. The newer is flown, compared and put right from first; the
// older, when its step comes, is compared and superseded - in two passes,
// and in one.
GLIDESLOPE_TEST(a_word_older_than_one_put_right_from_is_compared_and_superseded_never_put_right_from) {
    using glideslope::frontend::Held;
    using glideslope::frontend::OwnWords;
    std::size_t compared = 0;
    auto compare = [&](const OwnWords<int>::Placed&) {
        ++compared;
        return Held::compared;
    };
    // Two passes: the older held past the steps flown, the newer placed
    // earlier and put right from; the older's step flown in the next pass.
    OwnWords<int> two;
    two.read(0, 100, 50, 0.0, compare);
    two.read(1, 40, 50, 0.0, compare);
    const auto first = two.settle(50, 0.0, compare);
    check(first && first->word == 1, "the newer, flown, is put right from");
    const auto second = two.settle(100, 0.1, compare);
    check(!second, "the older, flown later, is not put right from");
    check(compared == 2 && two.superseded_late() == 1 && two.put_right_from_not_newest() == 0,
          "both compared; the older superseded late; none put right from but the newest");
    // One pass: both flown by the settle, the older released after the newer.
    compared = 0;
    OwnWords<int> one;
    one.read(0, 100, 50, 0.0, compare);
    one.read(1, 40, 50, 0.0, compare);
    const auto only = one.settle(100, 0.0, compare);
    check(only && only->word == 1 && compared == 2 && one.superseded_late() == 1,
          "in one pass the newer is put right from and the older superseded");
}


namespace {

// **A predicting client's words, built**: 25 a second, the server 4.8 steps
// on between them, each word's sample `difference(k)` plus a jitter of 0 to
// 6 steps repeating every seven words - the least of ten of them is the least of
// fifty, as through 60 ms of jitter. Each word is placed at the server's step
// less the clocks' difference held (sim::ClockDifference), and counted
// (frontend::StepsCounted) across a machine's stall at word `stall_at`, if
// any - eight words of its catching up, then MachineStalls' 60 - and a
// prediction begun again at `begun_at`, if any, which renumbers the steps
// and empties the window.
struct Flown {
    std::pair<std::uint64_t, std::uint64_t> counted;
    std::uint64_t unsettled = 0;
};

Flown flown_and_counted(int words, int stall_at, int begun_at,
                        const std::function<std::int64_t(int)>& difference) {
    using glideslope::frontend::StepsCounted;
    using glideslope::sim::ClockDifference;
    MachineStalls stalls;
    ClockDifference held;
    StepsCounted counted;
    for (int k = 0; k < words; ++k) {
        if (k == stall_at) {
            stalls.frame(100.0, 0.5, 0.0, (stall_at + 8) / 25.0);
        }
        if (k == begun_at) {
            held = ClockDifference{};
            counted.ended();
        }
        held.hear(difference(k) + (k * 3) % 7);
        const auto there = static_cast<std::uint64_t>(10000 + std::llround(k * 4.8));
        const auto here = static_cast<std::uint64_t>(static_cast<std::int64_t>(there) -
                                                     *held.value());
        const bool across = stalls.word(k / 25.0);
        counted.word(here, there, across,
                     StepsCounted::settled(held.size() >= glideslope::sim::offset_settled,
                                           held.value(),
                                           held.recent_least(glideslope::sim::pace_window),
                                           held.oldest_least(glideslope::sim::pace_window)));
    }
    return {counted.counted(), counted.unsettled()};
}

} // namespace

// **A counted steps run begins only once the clocks' difference has
// settled**, not at the 60th word after a machine's stall
// (frontend::StepsCounted): a starved macOS runner's server still catching up
// after them moved the difference 357 to 378 across the run counted, "570
// flown here while the server flew 590" (nightly 49522563588). Built: a
// catch-up climbing 21 steps over the hundred words after a stall, and one
// falling as far - each still moving 30 words past the stall's 60 - a jump of
// 20 steps with no stall, a prediction begun again and then climbing, and a
// steady flight, which must be counted whole. Each within the check's step a
// hundred and two (server_impaired.cmake), at least 120 of the server's
// steps counted. **Seen to fail** with every word taken as settled once the
// difference is known - the count as it was: the climb 780 to the server's
// 797, the fall 807 to 797, the jump 1108 to 1128, begun again 988 to 1008,
// each outside its 9 to 13 allowed (docs/status, 2026-12-16).
GLIDESLOPE_TEST(a_counted_steps_run_begins_only_once_a_stalls_catch_up_has_settled) {
    const auto ramp = [](int k, int from, int to, std::int64_t a, std::int64_t b) {
        if (k <= from) {
            return a;
        }
        if (k >= to) {
            return b;
        }
        return a + (b - a) * (k - from) / (to - from);
    };
    struct Case {
        const char* name;
        int stall_at;
        int begun_at;
        std::function<std::int64_t(int)> difference;
        bool steady;
    };
    const Case cases[] = {
        {"a catch-up climbing after a stall", 50, -1,
         [&](int k) { return ramp(k, 50, 150, 357, 378); }, false},
        {"a catch-up falling after a stall", 50, -1,
         [&](int k) { return ramp(k, 50, 150, 378, 357); }, false},
        {"a jump without a stall", -1, -1, [](int k) { return k < 100 ? 357 : 377; }, false},
        {"a prediction begun again, climbing", -1, 50,
         [&](int k) { return k < 50 ? 357 : ramp(k, 50, 150, 2027, 2048); }, false},
        {"a steady flight", -1, -1, [](int) { return std::int64_t{357}; }, true},
    };
    const int words = 260;
    std::size_t covered = 0;
    std::string wrong;
    for (const Case& c : cases) {
        // The situation built: past the stall's 8 and 60 words, still moving.
        if (c.stall_at >= 0) {
            const int after = c.stall_at + 8 + 60;
            check(std::llabs(c.difference(after + 30) - c.difference(after)) >= 5,
                  std::string(c.name) + ": still moving past the stall's 60 words");
        }
        const Flown f = flown_and_counted(words, c.stall_at, c.begun_at, c.difference);
        const auto here = static_cast<std::int64_t>(f.counted.first);
        const auto there = static_cast<std::int64_t>(f.counted.second);
        const std::int64_t allowed = there / 100 + 2;
        std::printf("%s: %lld steps here, %lld there, %llu unsettled\n", c.name,
                    static_cast<long long>(here), static_cast<long long>(there),
                    static_cast<unsigned long long>(f.unsettled));
        if (there < 120 || std::llabs(here - there) > allowed) {
            wrong += std::string(" ") + c.name + ": " + std::to_string(here) + " to " +
                     std::to_string(there) + ";";
        }
        // Steady, all is counted but the words before the difference is
        // known (sim::offset_settled): 24 words' steps, 115.
        if (c.steady && (f.unsettled > 115 || f.counted.second + f.unsettled + 5 < 1243)) {
            wrong += std::string(" ") + c.name + " not counted whole: " +
                     std::to_string(f.counted.second) + ", " + std::to_string(f.unsettled) +
                     " unsettled;";
        }
        ++covered;
    }
    check(wrong.empty(), "steps counted not the server's:" + wrong);
    check(covered == 5, "five flights built and counted: " + std::to_string(covered));
}
