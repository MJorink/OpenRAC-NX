// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frame pacing (game/common/frame_pacing.h): the frame-rate cap it picks from the setting, the
// display's refresh and vsync, and when the next frame is due. The expected values are arithmetic
// on the refresh rates and steps the test gives.

#include <chrono>
#include <cmath>

#include "game/common/frame_pacing.h"
#include "tests/check.h"

namespace {

using openrac::frontend::frame_pacing::frames_between_ticks;
using openrac::frontend::frame_pacing::limit;
using openrac::frontend::frame_pacing::next_due;
using openrac::frontend::frame_pacing::swap_interval;

// The cap follows the player's setting, the display's refresh and vsync.
void test_limit_from_setting_and_refresh() {
    CHECK(limit(120, false, true, 1.0 / 120) == 120);
    CHECK(limit(120, false, true, 1.0 / 60) == 60);
    CHECK(limit(120, false, true, 1.0 / 100) == 100);
    CHECK(limit(30, false, true, 1.0 / 120) == 30);
    CHECK(limit(120, false, false, 1.0 / 60) == 120);
    CHECK(limit(0, true, false, 1.0 / 120) == 120);
    CHECK(limit(0, false, true, 1.0 / 120) == 120);
    CHECK(limit(0, false, false, 1.0 / 60) == 0);
    CHECK(limit(120, false, true, 0) == 120);
    CHECK(limit(0, true, true, 0) == 0);
}

// Frames as fast as the tick (within 1 %) are not worth drawing between ticks; others are.
void test_frames_between_ticks() {
    CHECK(!frames_between_ticks(60, 60));
    CHECK(!frames_between_ticks(59.94, 60));
    CHECK(!frames_between_ticks(60, 60000.0 / 1001));
    CHECK(!frames_between_ticks(50, 50));
    CHECK(frames_between_ticks(60, 50));
    CHECK(frames_between_ticks(120, 60));
    CHECK(frames_between_ticks(30, 60));
    CHECK(frames_between_ticks(0, 60));
    CHECK(frames_between_ticks(60, 0));
}

// Returns the frames drawn in one second of 60 Hz ticks at the cap `cap`, each frame drawn,
// submitted and returned in 2 ms without waiting for vblank.
int frames_in_one_second(double cap) {
    using namespace std::chrono;
    const auto step = duration_cast<steady_clock::duration>(duration<double>(1.0 / cap));
    auto now = steady_clock::time_point{} + seconds(1);
    const auto start = now;
    steady_clock::time_point due{};
    int frames = 0;

    // One second of 60 Hz simulation ticks, with frames drawn between them.
    for (int tick = 0; tick < 60; ++tick) {
        const auto tick_time =
            start + duration_cast<steady_clock::duration>(duration<double>(tick / 60.0));
        const auto next_tick =
            start + duration_cast<steady_clock::duration>(duration<double>((tick + 1) / 60.0));
        now = std::max(now, tick_time) + milliseconds(1);

        // Frames run until the next tick is due; it ends on the time check or the break below.
        while (now < next_tick) {
            // A frame that is not due yet waits for its time.
            if (due > now) {
                now = due;
            }

            // The wait ran into the next tick, so the tick runs before another frame.
            if (now >= next_tick) {
                break;
            }

            const auto frame_start = now;

            now += milliseconds(2);  // draw, submit and return without waiting for vblank
            due = next_due(due, frame_start, now, step);
            ++frames;
        }
    }

    return frames;
}

// Rendering and simulation share a thread. Quick present calls must leave
// the next tick runnable, rather than appending a whole refresh wait.
void test_quick_presents_reach_the_cap() {
    // Each common refresh rate must reach its cap, give or take one frame, in one second of ticks.
    for (const int refresh : {60, 100, 120, 144}) {
        const double cap = limit(120, false, true, 1.0 / refresh);

        CHECK(std::abs(frames_in_one_second(cap) - static_cast<int>(cap)) <= 1);
    }
}

// The next frame is due one step after the last deadline, or after the frame's start for the first.
void test_next_due() {
    using namespace std::chrono;
    const auto start = steady_clock::time_point{} + seconds(1);

    CHECK(
        next_due({}, start, start + milliseconds(2), milliseconds(10)) == start + milliseconds(10)
    );
    CHECK(
        next_due(start, start + milliseconds(3), start + milliseconds(5), milliseconds(10))
        == start + milliseconds(10)
    );
    CHECK(
        next_due(start, start + seconds(1), start + seconds(1) + milliseconds(2), milliseconds(10))
        == start + seconds(1) + milliseconds(10)
    );
}

// Frames that are drawn before they are due, as a menu draws every tick under a cap below the tick
// rate, do not push the schedule ahead: however long the menu was open, play is held back for a
// frame or two. 59: a 60 Hz cap on a display that says 59.
void test_early_frames_do_not_hold_the_next_ones() {
    using namespace std::chrono;
    const auto tick = microseconds(16683);

    for (const double cap : {30.0, 59.0}) {
        const auto step = duration_cast<steady_clock::duration>(duration<double>(1.0 / cap));

        // A second in a menu and ten minutes: the wait after it does not grow with the time inside.
        for (const int ticks : {60, 36000}) {
            auto now = steady_clock::time_point{} + seconds(1);
            steady_clock::time_point due{};

            for (int i = 0; i < ticks; ++i) {
                due = next_due(due, now, now + milliseconds(2), step);
                now += tick;
            }

            CHECK(due <= now + 2 * step);
        }
    }
}

}  // namespace

// One frame a tick with vsync on or adaptive asks for mailbox (tear-free, non-blocking);
// vsync off and development switches stay immediate.
void test_swap_interval() {
    // Interpolating: follows the player's vsync setting directly.
    CHECK(swap_interval(false, true, 0) == 0);
    CHECK(swap_interval(false, true, 1) == 1);
    CHECK(swap_interval(false, true, 2) == -1);

    // One frame a tick (e.g. 60 Hz display for 59.94 Hz NTSC, or Original): mailbox when vsync is
    // on or adaptive, immediate when vsync is off.
    CHECK(swap_interval(false, false, 0) == 0);
    CHECK(swap_interval(false, false, 1) == 2);
    CHECK(swap_interval(false, false, 2) == 2);

    // Development switches (OPENRAC_UNCAPPED, OPENRAC_NO_BLEND) always stay immediate.
    CHECK(swap_interval(true, false, 0) == 0);
    CHECK(swap_interval(true, false, 1) == 0);
    CHECK(swap_interval(true, false, 2) == 0);
    CHECK(swap_interval(true, true, 1) == 0);
}

int main() {
    test_limit_from_setting_and_refresh();
    test_frames_between_ticks();
    test_quick_presents_reach_the_cap();
    test_next_due();
    test_early_frames_do_not_hold_the_next_ones();
    test_swap_interval();

    return openrac::test::result();
}
