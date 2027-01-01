// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frontend's pacing arithmetic for the frames drawn between ticks: the refresh a frame reaches,
// how far from one tick to the next the scene drawn for that refresh is, and whether the frame cap
// lets a frame start. Arithmetic on what it is given only: frontend.cpp passes in its pacing state
// and the cap it works out from the settings (frame_cap), so that tests/frontend_pacing_test.cpp
// can pin each result. The cap's own arithmetic and its schedule are frame_pacing.h's.

#pragma once

#include <algorithm>
#include <chrono>

namespace openrac::frontend {

// The frames between ticks show the game half a tick late, so that the next tick is ready before
// the refresh that needs it.
constexpr double kLagTicks = 0.5;

// The refresh a frame started at `now` is shown at: the first after the frame is drawn. `cost`:
// what drawing a frame takes, in seconds. `interval`: the display's refresh interval in seconds, 0
// when the display does not say. `last_swap`: the last swap that waited for a refresh, the clock's
// epoch when none did. Without an interval or such a swap, the time the frame is drawn by.
std::chrono::steady_clock::time_point shown_at(
    std::chrono::steady_clock::time_point now,
    double cost,
    double interval,
    std::chrono::steady_clock::time_point last_swap
);

// The player's low-latency frames do not hold the scene back: between() then stops at the next
// tick, which starts on time, and the frames drawn before it reach the kept tick. Without a swap
// that waits, the lag would only let them reach half way before the next tick came (the scene
// stood still for half a tick and then jumped).
constexpr double kLowLatencyLagTicks = 0.0;

// The time from which between() draws no more frames for the kept tick. `next_tick`: when the next
// tick is due; `lag`: how many ticks of `period` the scene runs behind; `cost`, `interval` and
// `last_swap` as for shown_at. With a lag: the next tick plus the lag. Without one (low-latency
// frames, the render thread): the refresh the next tick's own frame is shown at, so the refresh
// before it still gets a frame (else a 120 Hz display showed one frame a tick). When the swaps do
// not tell the refreshes (Vulkan), that frame is taken to come `first_shown` seconds after its
// tick, as the last tick's own frame did, less half a refresh so the two keep apart; 0: the next
// tick itself.
std::chrono::steady_clock::time_point between_limit(
    std::chrono::steady_clock::time_point next_tick,
    std::chrono::duration<double> period,
    double lag,
    double cost,
    double interval,
    std::chrono::steady_clock::time_point last_swap,
    double first_shown = 0.0
);

// How far the scene is from the last tick's to the kept one's at the refresh `display`, from 0 to
// 1: `tick` is when the kept tick came, `period` the game's tick length, and the scene runs `lag`
// ticks behind.
float tick_alpha(
    std::chrono::steady_clock::time_point display,
    std::chrono::steady_clock::time_point tick,
    std::chrono::duration<double> period,
    double lag = kLagTicks
);

// Whether the frame cap lets a frame start at `now` (within a millisecond: a sleep wakes that
// coarsely). `cap`: the frames a second it allows, 0 or less for none. `due`: when the cap lets the
// next frame start (frame_pacing::next_due), the clock's epoch before the first capped frame.
bool frame_may_start(
    double cap, std::chrono::steady_clock::time_point due, std::chrono::steady_clock::time_point now
);

// What the frame cap times: when a frame starts, or when it is shown.
enum class CapEdge {
    // The frame starts at its time and is shown as soon as it is drawn, so its frame time varies
    // with how long it takes to draw.
    Start,
    // The frame has a fixed time on the screen, one cap frame after the last (next_due from each
    // swap). It is drawn a little early, waits for that time before the swap, and is drawn for
    // that moment: even frame times and motion, for about 1-2 ms of latency. Only when there are
    // more frames than ticks: with one frame a tick the frame cannot start before the tick ends,
    // so a fixed time would be missed or drift later.
    Present,
};

// How long before its time a frame held by its showing starts: what a frame costs (`cost`), three
// times how much that moves from frame to frame (`spread`) and a margin, in seconds, and no more
// than the cap's frame (`step`).
double present_lead(double cost, double spread, double step);

// How long a tick may start late to let a Present frame out first, in seconds. This keeps the
// frames even however they fall between the ticks. At most one cap frame (`step`), the lag
// (`lag` ticks of `period`), and what still lets the tick's own work (`tick_work`) end within
// half a tick of its time; 0 if nothing is left. The tick's logic and alpha do not change.
double tick_slip(double step, double period, double lag, double tick_work);

// When a frame held to `due` (by `edge`) may start: `due` itself, or `lead` seconds before it when
// it is held by its showing. The clock's epoch (no frame held yet) stays the epoch.
std::chrono::steady_clock::time_point cap_start(
    CapEdge edge, std::chrono::steady_clock::time_point due, double lead
);

// How early a tick's own frame may start before the frame cap's `due` (session 55). The cap's
// schedule counts from frame starts (frame_pacing::next_due); a tick's frame starts when the
// tick's work and the wait for the last frame are done, which varies from tick to tick by several
// milliseconds. Against the 1 ms of frame_may_start, a tick that finished its work sooner than the
// one the schedule counts from was held back, although the game's ticks already come no faster
// than the cap. So, when the cap is at least the tick rate (`step` at most `tick_period`, 0.25 ms
// of rounding allowed: 1/60 s is 16.6667 ms, a tick 16.666 ms) and no frame was drawn between
// ticks since the last tick's frame (`after_between` false): half a step, so that only a frame
// sooner than half a cap's frame after the last is held back (a tick run at once after a late
// one). Otherwise, the 1 ms: a cap under the tick rate chooses ticks by it, and a frame between
// ticks has taken the cap's slot. The schedule stays the cap's (previous due plus a step, but for
// cap_pull), so the rate over time is not above the cap.
std::chrono::steady_clock::duration tick_frame_tolerance(
    double cap, std::chrono::duration<double> tick_period, bool after_between
);

// Whether the frame cap lets a tick's own frame start at `now`: as frame_may_start, with
// tick_frame_tolerance in place of its millisecond.
bool tick_frame_may_start(
    double cap,
    std::chrono::steady_clock::time_point due,
    std::chrono::steady_clock::time_point now,
    std::chrono::duration<double> tick_period,
    bool after_between
);

// How much sooner than a step after the last the cap's next frame is due, given how long before the
// cap's time (`early`) the last tick had its own frame ready. With a cap of one frame a tick (step
// and period alike within 0.25 ms) nothing else brings the two together again: after a stall the
// schedule stood as far from the ticks as the stall left it, and about half a step away it drew and
// held back the ticks' frames in turn, for seconds (swaps 9, 24 and 33 ms apart on Veldin). A
// quarter of what `early` is over a quarter of a step, at most a sixteenth of a step: well clear of
// that edge within half a second, no two frames noticeably closer, and the ticks' usual unevenness
// left alone. None under any other cap.
std::chrono::steady_clock::duration cap_pull(
    double cap,
    std::chrono::duration<double> tick_period,
    std::chrono::steady_clock::duration early
);

// How long after its time the next tick may start to let the last tick's picture out first, when the
// render thread is just short of done with it. The picture is swapped by the game thread: missed by a
// fraction of a millisecond, it waited for the whole of the next tick's game code, and the swaps came
// 24 and 8 ms apart in turn (Veldin's heavier stretches). 0.15 of a tick, 2.5 ms at 60 a second, and
// only with a cap of one frame a tick (as for cap_pull); none otherwise. The ticks' schedule is
// absolute, so a tick started late does not move the ones after it.
std::chrono::steady_clock::duration picture_grace(double cap, std::chrono::duration<double> tick_period);

// Whether the pictures are swapped after the next tick's game code instead of before the tick. Where a
// tick's work and its picture take a little more than a tick together, the picture misses the tick
// (and picture_grace) every few ticks: swapped late once, in time the next time, the swaps came 24 and
// 8 ms apart in turn (Novalis). After a miss every picture is therefore swapped where the late one was,
// one tick after another, until they have been done well before the tick for a second. Each beginning and
// end moves the swaps once by 5 to 9 ms; with the player's `switch_steady_frames` it does not end.
class PictureHold {
public:
    // How long before the next tick a picture is done to count as in time while they are held.
    static constexpr std::chrono::microseconds kEarly{1000};
    // So many in a row end it.
    static constexpr int kInTime = 60;

    bool held() const { return m_held; }
    // A picture was not done by the tick.
    void missed() {
        m_held = true;
        m_in_time = 0;
    }
    // While held: a picture was done kEarly before the tick, or not. True: it waits for the swap after the
    // game code; false: the hold has ended, it is swapped now. `stay`: it does not end.
    bool keeps(bool in_time, bool stay = false) {
        m_in_time = in_time ? std::min(m_in_time + 1, kInTime) : 0;
        m_held = stay || m_in_time < kInTime;
        return m_held;
    }
    void clear() { *this = {}; }

private:
    bool m_held = false;
    int m_in_time = 0;
};

}  // namespace openrac::frontend
