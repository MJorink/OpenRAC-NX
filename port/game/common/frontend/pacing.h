// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frontend's pacing arithmetic for the frames drawn between ticks: when a frame is shown,
// how far from one tick to the next the scene drawn for that refresh is, and whether the frame cap
// lets a frame start. Arithmetic on what it is given only: frontend.cpp passes in its pacing state
// and the cap it works out from the settings (frame_cap), so that tests/frontend_pacing_test.cpp
// can pin each result. The cap's own arithmetic and its schedule are frame_pacing.h's.

#pragma once

#include <chrono>
#include <cstdint>

namespace openrac::frontend {

// The frames between ticks show the game half a tick late, so that the next tick is ready before
// the refresh that needs it.
constexpr double kLagTicks = 0.5;

// Whether pacing can omit a tick's own frame after `skipped` omissions in a row.
// Recording every tick needs its picture even when drawing takes longer than a tick.
[[nodiscard]] constexpr bool may_skip_late_frame(
    std::chrono::duration<double> late,
    std::chrono::duration<double> period,
    int skipped,
    bool recording
) {
    // Bound consecutive omitted pictures so a heavily loaded game still presents regularly.
    constexpr int kMostSkipped = 3;

    return !recording && late > period && skipped < kMostSkipped;
}

// When a frame started at `now` is shown: once it is drawn, `cost` seconds later. A present does
// not say which refresh showed the frame, so there is no refresh to count from.
std::chrono::steady_clock::time_point shown_at(
    std::chrono::steady_clock::time_point now, double cost
);

// The player's low-latency frames do not hold the scene back: between() then stops at the next
// tick, which starts on time, and the frames drawn before it reach the kept tick. Without a swap
// that waits, the lag would only let them reach half way before the next tick came (the scene
// stood still for half a tick and then jumped).
constexpr double kLowLatencyLagTicks = 0.0;

// The time from which between() draws no more frames for the kept tick. `next_tick`: when the next
// tick is due; `lag`: how many ticks of `period` the scene runs behind; `interval`: the
// display's refresh interval in seconds, 0 when the display does not say. With a lag: the next tick
// plus the lag. Without one (low-latency frames, the render thread): the next tick's own frame is
// taken to come `first_shown` seconds after its tick, as the last tick's own frame did, less half a
// refresh so the two keep apart (so the refresh before it still gets a frame, else a 120 Hz display
// showed one frame a tick); 0: the next tick itself.
std::chrono::steady_clock::time_point between_limit(
    std::chrono::steady_clock::time_point next_tick,
    std::chrono::duration<double> period,
    double lag,
    double interval,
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

// How long the kept picture lasts, for a game that may show one for several ticks (30 pictures a
// second at 60 ticks): the frames drawn until the next one then move over all of them.
//
// The game's clock still wakes once a tick; the ticks after a picture's first bring none. That is
// known only once it has happened, so a picture is taken to last as long as the one before it did.
// Only the window's thread uses it. SplitClock is for a game whose split screens alone may last a
// second tick: theirs move from when each was due.
class PictureClock {
public:
    // The most ticks that a picture lasts. After more the game waited, and the next picture does not
    // go on from this one.
    static constexpr int kMostTicks = 4;

    // Starts a picture and returns whether the one before it is where its motion starts. `spans`:
    // the game may show this kind of picture for several ticks. `gap`: how many of the run's frames
    // ago the last picture was kept; the ticks it was held for count as frames or do not. `due`:
    // when its tick was due, `period`: how long a tick is, `shown`: how long after `due` the first
    // frame of the picture is seen.
    bool capture(
        bool spans,
        std::uint64_t gap,
        std::chrono::steady_clock::time_point due,
        std::chrono::duration<double> period,
        std::chrono::duration<double> shown
    );

    // Takes a tick that brought no picture, and returns whether the kept one goes on moving in it.
    bool hold();

    // Whether the kept picture is of the kind that may last several ticks.
    [[nodiscard]] bool active() const { return m_spans; }

    // Whether the kept picture is taken to last several ticks.
    [[nodiscard]] bool several_ticks() const { return m_ticks > 1; }

    // Whether the kept picture is past its first tick, and still moves. One of several ticks is
    // seen late (m_lag), and may move in the tick after its last too.
    [[nodiscard]] bool continuing() const {
        return m_held > 0 && m_held < m_ticks + (several_ticks() ? 1 : 0);
    }

    // Whether the kept picture has moved for as long as it was taken to last, and stands.
    [[nodiscard]] bool stands() const { return m_held > 0 && !continuing(); }

    // Returns how long the kept picture is taken to last.
    [[nodiscard]] std::chrono::duration<double> span() const { return m_span; }

    // Returns how far the scene is from the last picture's to the kept one's at the refresh
    // `display`, from 0 to 1.
    [[nodiscard]] float alpha(std::chrono::steady_clock::time_point display) const;

private:
    bool m_spans = false;                             // See active().
    int m_held = 0;                                   // How many ticks without a picture followed.
    int m_ticks = 1;                                  // How many ticks it is taken to last.
    std::chrono::steady_clock::time_point m_start{};  // When its motion starts.
    std::chrono::duration<double> m_span{};           // See span().
    // How long after its tick was due a picture is seen, as a rule. A game that needs more than a
    // tick for a picture that lasts two brings each one late, and is on time all the same: counted
    // from when it was due, the motion would be over before anybody saw it.
    std::chrono::duration<double> m_lag{};
};

// The game clock still wakes once a tick. A split picture may cover a second tick without
// another capture. Measure that gap only across an actual unsent blank, never a skipped capture.
class SplitClock {
public:
    // Starts a picture and returns whether the previous one is its interpolation source.
    // `gap` counts blanks since the last capture, `tick` and `late` are set_tick's.
    bool capture(
        bool split,
        std::uint64_t gap,
        std::chrono::steady_clock::time_point tick,
        std::chrono::duration<double> period,
        std::chrono::duration<double> late
    );

    // The first blank without a send confirms the gap for the next capture. Returns whether
    // this picture already has a second half to draw. Longer waits leave the picture standing.
    bool hold();

    [[nodiscard]] bool active() const { return m_split; }

    [[nodiscard]] bool two_ticks() const { return m_ticks == 2; }

    [[nodiscard]] std::chrono::duration<double> span() const { return m_span; }

    [[nodiscard]] bool continuing() const { return m_held && two_ticks(); }

    [[nodiscard]] float alpha(std::chrono::steady_clock::time_point display) const;

private:
    bool m_split = false;
    bool m_held = false;
    int m_ticks = 1;
    std::chrono::steady_clock::time_point m_start{};
    std::chrono::duration<double> m_span{};
};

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

}  // namespace openrac::frontend
