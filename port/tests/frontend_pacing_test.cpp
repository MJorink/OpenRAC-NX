// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frontend's pacing arithmetic (game/common/frontend/pacing.h): the refresh a frame is shown
// at, how far between ticks the scene is at a refresh for the PAL and NTSC tick rates, how long a
// picture lasts that a game may show for several ticks, and when the frame cap lets a frame start.
// Characterisation tests: they pin what the functions return, so a change to them cannot move a
// value unseen. Each expected value is written as the arithmetic that gives it. The clock is never
// read: every time is an offset from a fixed point.

#include <chrono>
#include <cmath>

#include "check.h"
#include "game/common/frame_pacing.h"
#include "game/common/frontend/pacing.h"

namespace {

using openrac::frontend::between_limit;
using openrac::frontend::cap_start;
using openrac::frontend::CapEdge;
using openrac::frontend::frame_may_start;
using openrac::frontend::kLagTicks;
using openrac::frontend::kLowLatencyLagTicks;
using openrac::frontend::may_skip_late_frame;
using openrac::frontend::PictureClock;
using openrac::frontend::present_lead;
using openrac::frontend::shown_at;
using openrac::frontend::tick_alpha;
using openrac::frontend::tick_slip;
using std::chrono::duration;
using std::chrono::duration_cast;
using std::chrono::milliseconds;
using std::chrono::steady_clock;

// The game's tick rates: PAL's 50 a second and NTSC's 60.
constexpr int kTickRates[] = {50, 60};

// The frame caps the player can choose from, with 0 for none.
constexpr double kCaps[] = {0.0, 30.0, 60.0, 120.0, 144.0};

// A 60 Hz display's refresh interval, in seconds.
constexpr double kRefresh = 1.0 / 60.0;

// What drawing a frame costs, in seconds (4 ms).
constexpr double kCost = 0.004;

// How far apart two alphas may be and still be the same result of double to float arithmetic.
constexpr float kTolerance = 1e-5f;

// A fixed point on the steady clock, away from its epoch (which stands for "never").
steady_clock::time_point start() {
    return steady_clock::time_point{} + std::chrono::seconds(100);
}

// `seconds` as the steady clock's duration, cut as the frontend cuts it.
steady_clock::duration span(double seconds) {
    return duration_cast<steady_clock::duration>(duration<double>(seconds));
}

// True when `a` and `b` differ by at most kTolerance.
bool near(float a, float b) {
    return (a > b ? a - b : b - a) <= kTolerance;
}

// A recording keeps every late picture, while ordinary play skips at most three in a row.
void test_recording_keeps_late_frames() {
    constexpr int kSkipLimit = 3;
    constexpr auto kPeriod = milliseconds(20);  // One tick at 50 Hz.
    constexpr auto kLate = kPeriod + milliseconds(1);

    CHECK(!may_skip_late_frame(kPeriod, kPeriod, 0, false));

    // Each of these frames could be dropped during ordinary play.
    for (int skipped = 0; skipped < kSkipLimit; ++skipped) {
        CHECK(may_skip_late_frame(kLate, kPeriod, skipped, false));
        CHECK(!may_skip_late_frame(kLate, kPeriod, skipped, true));
    }

    CHECK(!may_skip_late_frame(kLate, kPeriod, kSkipLimit, false));
}

// A frame is shown when it is drawn.
void test_a_frame_is_shown_when_drawn() {
    const auto now = start();

    CHECK(shown_at(now, kCost) == now + span(kCost));
}

// The scene is at the last tick until half a tick has passed, and at the kept one a tick later.
void test_the_alpha_is_held_at_the_edges_of_a_tick() {
    // PAL's tick and NTSC's.
    for (const int rate : kTickRates) {
        const duration<double> period{1.0 / rate};
        const auto tick = start();

        // Before the tick and up to the lag, 0.
        CHECK(tick_alpha(tick - milliseconds(1), tick, period) == 0.0f);
        CHECK(tick_alpha(tick, tick, period) == 0.0f);
        CHECK(tick_alpha(tick + span(kLagTicks / rate) - milliseconds(1), tick, period) == 0.0f);
        // A tick and a half on (the lag and the whole tick), and after it, 1.
        CHECK(tick_alpha(tick + span((1.0 + kLagTicks) / rate), tick, period) == 1.0f);
        CHECK(tick_alpha(tick + span(5.0 / rate), tick, period) == 1.0f);
    }
}

// Between the edges the alpha runs straight from 0 to 1 over one tick.
void test_the_alpha_runs_over_a_tick() {
    // PAL's tick and NTSC's.
    for (const int rate : kTickRates) {
        const duration<double> period{1.0 / rate};
        const auto tick = start();

        // One tick on is half a tick past the lag: 0.5.
        CHECK(near(tick_alpha(tick + span(1.0 / rate), tick, period), 0.5f));
        // A quarter of a tick past the lag: 0.25.
        CHECK(near(tick_alpha(tick + span((kLagTicks + 0.25) / rate), tick, period), 0.25f));
    }
}

// Without the lag (low-latency frames) the alpha runs from 0 at the tick to 1 a tick later,
// so the frames drawn before the next tick reach the kept tick.
void test_the_alpha_without_a_lag_reaches_the_kept_tick() {
    // PAL's tick and NTSC's.
    for (const int rate : kTickRates) {
        const duration<double> period{1.0 / rate};
        const auto tick = start();

        CHECK(tick_alpha(tick, tick, period, kLowLatencyLagTicks) == 0.0f);
        CHECK(near(tick_alpha(tick + span(0.5 / rate), tick, period, kLowLatencyLagTicks), 0.5f));
        CHECK(near(tick_alpha(tick + span(1.0 / rate), tick, period, kLowLatencyLagTicks), 1.0f));
        CHECK(tick_alpha(tick + span(5.0 / rate), tick, period, kLowLatencyLagTicks) == 1.0f);
    }
}

// No cap, or no capped frame yet, lets every frame start.
void test_no_cap_lets_a_frame_start() {
    const auto now = start();

    // Every cap, with no frame capped yet.
    for (const double cap : kCaps) {
        CHECK(frame_may_start(cap, steady_clock::time_point{}, now));
    }

    CHECK(frame_may_start(0.0, now + std::chrono::seconds(1), now));
    CHECK(frame_may_start(-1.0, now + std::chrono::seconds(1), now));
}

// A cap holds a frame until a millisecond before its due time, for each cap the player can pick.
void test_a_cap_holds_a_frame_until_it_is_due() {
    // Each cap the player can pick.
    for (const double cap : kCaps) {
        // No cap has no schedule to hold to.
        if (cap <= 0.0) {
            continue;
        }

        const auto step = span(1.0 / cap);
        const auto started = start();

        // The first capped frame drew in 1 ms: the next is due a step after it started.
        const auto due =
            openrac::frontend::frame_pacing::next_due({}, started, started + milliseconds(1), step);
        CHECK(due == started + step);
        CHECK(!frame_may_start(cap, due, due - milliseconds(2)));
        CHECK(frame_may_start(cap, due, due - milliseconds(1)));
        CHECK(frame_may_start(cap, due, due));
        CHECK(frame_may_start(cap, due, due + step));
    }
}

// With the lag, frames between ticks stop at the refresh the next tick is shown at that much later.
void test_frames_between_ticks_stop_a_lag_after_the_next_tick() {
    // PAL's tick and NTSC's.
    for (const int rate : kTickRates) {
        const duration<double> period(1.0 / rate);
        const auto next_tick = start() + span(period.count());
        const auto lagged = next_tick + duration_cast<steady_clock::duration>(period * kLagTicks);

        CHECK(between_limit(next_tick, period, kLagTicks, kRefresh) == lagged);
        CHECK(between_limit(next_tick, period, kLagTicks, 0.0) == lagged);
    }
}

// Low-latency frames stop at the next tick when its own frame's time is not known.
void test_low_latency_frames_stop_at_the_next_tick() {
    const duration<double> period(1.0 / 60.0);
    const auto next_tick = start() + span(period.count());

    CHECK(between_limit(next_tick, period, kLowLatencyLagTicks, 0.0) == next_tick);
    CHECK(between_limit(next_tick, period, kLowLatencyLagTicks, kRefresh) == next_tick);
}

// The render thread on Vulkan, whose swaps do not tell the refreshes, on a 120 Hz display at 60
// ticks a second: the tick's own frame is to be shown 9.2 ms after its tick (the tick's game logic,
// then drawing), so the next frame, a refresh later, comes 17.5 ms after it, past the next tick
// but before the next tick's own frame (at 25.9 ms). It is drawn: held to the next tick, every
// tick whose own frame came over half a tick late showed one frame (the Odin 3 on Maktar Nebula).
void test_render_thread_frames_reach_the_refresh_before_the_next_tick_frame() {
    constexpr double kFast = 1.0 / 120.0;
    const duration<double> period(1.0 / 60.0);
    const auto next_tick = start() + span(period.count());
    const double first_shown = 0.0092;
    const auto display = start() + span(first_shown + kFast);

    CHECK(display > next_tick);
    const auto limit = between_limit(next_tick, period, kLowLatencyLagTicks, kFast, first_shown);

    CHECK(display < limit);
    // Half a refresh before the next tick's own frame: a frame for that refresh is left out.
    CHECK(limit == next_tick + span(first_shown - kFast / 2.0));
    CHECK(!(next_tick + span(first_shown) < limit));
    // Its own frame shown less than half a refresh after the tick: the next tick is the limit.
    CHECK(between_limit(next_tick, period, kLowLatencyLagTicks, kFast, 0.003) == next_tick);
}

// Held by its start, a frame starts at its time; held by its showing, its lead before it, the lead
// being its cost, three times its spread and half a millisecond, no more than the cap's frame.
void test_a_frame_held_by_its_showing_starts_its_lead_early() {
    const auto due = start();

    CHECK(cap_start(CapEdge::Start, due, 0.003) == due);
    CHECK(cap_start(CapEdge::Present, due, 0.003) == due - span(0.003));
    CHECK(cap_start(CapEdge::Present, {}, 0.003) == steady_clock::time_point{});
    CHECK(std::abs(present_lead(0.002, 0.0005, 1.0 / 144.0) - 0.004) < 1e-12);
    CHECK(present_lead(0.010, 0.001, 1.0 / 144.0) == 1.0 / 144.0);
}

// How long the next tick may wait for a frame shown after its time: a cap's frame, the lag's half
// tick, or what leaves the tick's work done by half a tick after its time, the least of them.
void test_the_tick_waits_for_a_frame_no_longer_than_its_work_allows() {
    const double period = 1.0 / 60.0;

    CHECK(tick_slip(1.0 / 144.0, period, kLagTicks, 0.001) == 1.0 / 144.0);
    CHECK(tick_slip(1.0 / 60.0, period, kLagTicks, 0.0) == 0.5 * period);
    CHECK(
        std::abs(tick_slip(1.0 / 144.0, period, kLagTicks, 0.004) - (0.5 * period - 0.004)) < 1e-12
    );
    CHECK(tick_slip(1.0 / 144.0, period, kLagTicks, 0.010) == 0.0);
    CHECK(tick_slip(1.0 / 144.0, period, kLowLatencyLagTicks, 0.001) == 0.0);
}

// A picture every `ticks` ticks, each as many units further, shown at `rate` refreshes a second:
// every frame has moved on by the time since the last one, across all of the picture's ticks, with
// the refreshes' `jitter` in seconds too. Each picture is seen a little after its tick was due.
// `counted`: a tick without a picture is a frame of the run.
void check_long_picture_motion(int ticks, int rate, double jitter, bool counted) {
    constexpr double kTicks = 60.0;
    constexpr double kSeen = 0.006;
    const duration<double> period(1.0 / kTicks);
    const duration<double> seen(kSeen);
    const auto gap = static_cast<std::uint64_t>(counted ? ticks : 1);
    PictureClock clock;

    // A picture before the first refresh, held as long as the others: from then on it is known.
    CHECK(!clock.capture(true, 1, start() - span(ticks / kTicks), period, seen));

    for (int held = 1; held < ticks; ++held) {
        CHECK(!clock.hold());
        CHECK(clock.stands());
    }

    int tick = -1;
    float shown = 0.0f;
    double last = 0.0;

    // A second of refreshes, the first a little after a picture is seen.
    for (int n = 0; n < rate; ++n) {
        const double time = (n + 0.3) / rate + jitter * ((n * 7) % 5 - 2);

        // The ticks up to this refresh: a picture, then none.
        while (tick < static_cast<int>(time * kTicks)) {
            ++tick;

            if (tick % ticks == 0) {
                CHECK(clock.capture(true, gap, start() + span(tick / kTicks), period, seen));
                CHECK(clock.several_ticks());
            } else {
                CHECK(clock.hold() && !clock.stands());
            }
        }

        const float from = static_cast<float>(tick - tick % ticks);
        const float place =
            from + static_cast<float>(ticks) * clock.alpha(start() + span(kSeen + time));

        // The picture kept at tick 0 starts at 0, a unit a tick.
        CHECK(std::abs(place - shown - static_cast<float>((time - last) * kTicks)) < 1e-3f);
        shown = place;
        last = time;
    }
}

// A game's picture that lasts several ticks moves evenly over all of them, whatever the display's
// rate.
void test_a_long_picture_moves_evenly() {
    constexpr double kJitter = 0.0004;

    // Displays at the tick's rate, at whole multiples of it, and one that is neither.
    for (const int rate : {60, 120, 144, 240}) {
        check_long_picture_motion(2, rate, 0.0, true);
        check_long_picture_motion(2, rate, kJitter, false);
        check_long_picture_motion(3, rate, kJitter, true);
    }
}

// Pictures that are seen late, each by as much and by more than a tick, move over the whole time until
// the next one is seen.
void test_late_pictures_move_until_the_next() {
    const duration<double> period(1.0 / 60.0);
    const duration<double> late(0.020);
    auto due = start();
    PictureClock clock;

    CHECK(!clock.capture(true, 1, due, period, late));

    // Ten pictures: the first of them is known to last two ticks.
    for (int n = 0; n < 10; ++n) {
        due += span(2.0 / 60.0);
        clock.hold();
        CHECK(clock.capture(true, 1, due, period, late));
        CHECK(clock.alpha(due + span(0.020)) < 1e-5f);
        CHECK(std::abs(clock.alpha(due + span(0.020 + 1.0 / 60.0)) - 0.5f) < 1e-5f);
    }
}

// One late picture among others that are in time moves the next ones by a part of its lateness.
void test_a_late_picture_moves_the_others_little() {
    const duration<double> period(1.0 / 60.0);
    const duration<double> span_of_two = 2 * period;
    auto due = start();
    PictureClock clock;

    CHECK(!clock.capture(true, 1, due, period, {}));

    // The second to last is 8 ms late.
    for (const double late : {0.0, 0.0, 0.008, 0.0}) {
        due += span(2.0 / 60.0);
        clock.hold();
        CHECK(clock.capture(true, 1, due, period, duration<double>(late)));
    }

    // A quarter of it, then three quarters of that.
    CHECK(std::abs(clock.alpha(due + span(0.0015)) - 0.0f) < 1e-5f);
    CHECK(std::abs(clock.alpha(due + span(0.0015 + 1.0 / 60.0)) - 0.5f) < 1e-5f);
    CHECK(clock.span() == span_of_two);
}

// A picture that is held for longer than the last one moves on for a tick, as it was seen late, then
// stands, and the next one is taken to last as long.
void test_a_longer_picture_stands() {
    const duration<double> period(1.0 / 60.0);
    PictureClock clock;

    CHECK(!clock.capture(true, 1, start(), period, {}));
    CHECK(!clock.hold());
    CHECK(clock.capture(true, 1, start() + span(2.0 / 60.0), period, {}));
    CHECK(clock.hold() && !clock.stands());
    CHECK(clock.hold() && !clock.stands());
    CHECK(!clock.hold() && clock.stands());
    CHECK(clock.alpha(start() + span(4.5 / 60.0)) == 1.0f);
    CHECK(clock.capture(true, 1, start() + span(6.0 / 60.0), period, {}));
    CHECK(clock.span() == 4 * period);
}

// A game that starts to draw every tick has one-tick pictures at once, each from the one before.
void test_a_picture_every_tick_lasts_one() {
    const duration<double> period(1.0 / 60.0);
    PictureClock clock;

    CHECK(!clock.capture(true, 1, start(), period, {}));
    CHECK(!clock.hold());
    CHECK(clock.capture(true, 2, start() + span(2.0 / 60.0), period, {}));
    CHECK(clock.several_ticks());
    CHECK(clock.capture(true, 1, start() + span(3.0 / 60.0), period, {}));
    CHECK(!clock.several_ticks());
    CHECK(clock.span() == period);
}

// A picture left out, or a long wait, leaves the next with nothing to move from.
void test_a_gap_ends_a_pictures_motion() {
    const duration<double> period(1.0 / 60.0);
    PictureClock clock;

    CHECK(!clock.capture(true, 1, start(), period, {}));
    // Two frames on without a tick held between: a picture was left out.
    CHECK(!clock.capture(true, 2, start(), period, {}));

    // One tick more than a picture lasts.
    for (int held = 0; held < PictureClock::kMostTicks; ++held) {
        CHECK(!clock.hold());
    }

    CHECK(!clock.capture(true, PictureClock::kMostTicks + 1, start(), period, {}));
}

// A game that never shows a picture for several ticks: one tick each, as if the clock were not
// there.
void test_other_pictures_keep_one_tick() {
    const duration<double> period(1.0 / 60.0);
    PictureClock clock;

    CHECK(clock.capture(false, 1, start(), period, {}));
    CHECK(!clock.active());
    CHECK(!clock.hold());
    CHECK(!clock.continuing() && !clock.stands());
    // Ticks that are no frames of the run come between no two pictures, however many they are.
    CHECK(!clock.hold() && !clock.active());
    CHECK(clock.capture(false, 1, start(), period, {}));
    // The tick after a held one is not next to the last picture, as the tick numbers say.
    CHECK(!clock.capture(false, 2, start(), period, {}));
    CHECK(!clock.several_ticks());
    CHECK(clock.span() == period);
}

// Feed pictures moving two units every two blanks. The 144 Hz refresh walks across both
// blank boundaries. With jitter, distance must still track display time, not frame number.
void test_split_steps(int hz, bool jitter) {
    const duration<double> period{1.0 / 60.0};
    openrac::frontend::SplitClock clock;
    CHECK(!clock.capture(true, 1, start() - span(2 * period.count()), period, {}));
    CHECK(!clock.hold());

    int blank = -1;
    float previous = 0.0f;
    double last = 0.0;

    for (int n = 0; n < hz; ++n) {
        const double offset = jitter ? 0.0004 * ((n * 7) % 5 - 2) : 0.0;
        const double t = (n + 0.3) / hz + offset;

        while (blank < static_cast<int>(t * 60.0)) {
            ++blank;
            if (blank % 2 == 0) {
                CHECK(clock.capture(true, 2, start() + span(blank / 60.0), period, {}));
                CHECK(clock.two_ticks());
            } else {
                CHECK(clock.hold());
            }
        }

        const float from = static_cast<float>(blank - blank % 2);
        const float to = from + 2.0f;
        const float x = from + (to - from) * clock.alpha(start() + span(t));
        CHECK(x > previous);
        CHECK(near(x - previous, static_cast<float>((t - last) * 60.0)));
        previous = x;
        last = t;
    }
}

void test_split_cadence() {
    for (int hz : {60, 120, 144, 240}) {
        test_split_steps(hz, false);
        test_split_steps(hz, true);
    }

    const duration<double> period{1.0 / 60.0};
    openrac::frontend::SplitClock clock;
    CHECK(!clock.capture(true, 1, start(), period, {}));
    CHECK(!clock.hold());
    // The port supplied now instead of the due time after a late loop.
    const auto due = start() + span(2.0 / 60.0);
    CHECK(clock.capture(true, 2, due + milliseconds(20), period, milliseconds(20)));
    CHECK(clock.hold());
    CHECK(near(clock.alpha(due + milliseconds(20)), 0.6f));
    CHECK(near(clock.alpha(due + milliseconds(30)), 0.9f));
    CHECK(clock.alpha(due + milliseconds(34)) == 1.0f);

    // A console drawing every update switches back to one period immediately.
    CHECK(clock.capture(true, 2, due + span(2.0 / 60.0), period, {}));
    CHECK(clock.capture(true, 1, due + milliseconds(50), period, {}));
    CHECK(!clock.two_ticks());
    CHECK(near(clock.alpha(due + milliseconds(60)), 0.6f));

    // Neither a skipped capture nor a loading wait counts as an intervening blank.
    CHECK(!clock.capture(true, 2, start(), period, {}));
    CHECK(!clock.hold());
    CHECK(!clock.hold());
    CHECK(!clock.capture(true, 3, start(), period, {}));
    CHECK(!clock.capture(false, 1, start(), period, {}));
    CHECK(clock.capture(false, 1, start(), period, {}));
    CHECK(!clock.hold());
    CHECK(!clock.capture(false, 2, start(), period, {}));
}

}  // namespace

// Runs the frontend's frame and tick pacing checks.
int main() {
    test_a_long_picture_moves_evenly();
    test_late_pictures_move_until_the_next();
    test_a_late_picture_moves_the_others_little();
    test_a_longer_picture_stands();
    test_a_picture_every_tick_lasts_one();
    test_a_gap_ends_a_pictures_motion();
    test_other_pictures_keep_one_tick();
    test_split_cadence();
    test_recording_keeps_late_frames();
    test_a_frame_is_shown_when_drawn();
    test_the_alpha_is_held_at_the_edges_of_a_tick();
    test_the_alpha_runs_over_a_tick();
    test_the_alpha_without_a_lag_reaches_the_kept_tick();
    test_no_cap_lets_a_frame_start();
    test_a_cap_holds_a_frame_until_it_is_due();
    test_frames_between_ticks_stop_a_lag_after_the_next_tick();
    test_low_latency_frames_stop_at_the_next_tick();
    test_render_thread_frames_reach_the_refresh_before_the_next_tick_frame();
    test_a_frame_held_by_its_showing_starts_its_lead_early();
    test_the_tick_waits_for_a_frame_no_longer_than_its_work_allows();

    return openrac::test::result();
}
