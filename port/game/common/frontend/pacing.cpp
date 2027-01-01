// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The frontend's pacing arithmetic (pacing.h).

#include "game/common/frontend/pacing.h"

#include <algorithm>
#include <cmath>

namespace openrac::frontend {

using std::chrono::duration;
using std::chrono::duration_cast;
using std::chrono::steady_clock;

steady_clock::time_point shown_at(steady_clock::time_point now, double cost) {
    return now + duration_cast<steady_clock::duration>(duration<double>(cost));
}

steady_clock::time_point between_limit(
    steady_clock::time_point next_tick,
    duration<double> period,
    double lag,
    double interval,
    double first_shown
) {
    // A scene that runs behind its tick keeps drawing until the next tick plus that lag.
    if (lag > 0.0) {
        return next_tick + duration_cast<steady_clock::duration>(period * lag);
    }

    // The next tick's frame is taken to show `first_shown` after its tick, less half a refresh.
    const double after = std::max(0.0, first_shown - std::max(interval, 0.0) / 2.0);

    return next_tick + duration_cast<steady_clock::duration>(duration<double>(after));
}

float tick_alpha(
    steady_clock::time_point display,
    steady_clock::time_point tick,
    duration<double> period,
    double lag
) {
    const double t = duration<double>(display - tick).count() / period.count() - lag;

    return static_cast<float>(std::clamp(t, 0.0, 1.0));
}

bool PictureClock::capture(
    bool spans,
    std::uint64_t gap,
    steady_clock::time_point due,
    duration<double> period,
    duration<double> shown
) {
    // The part of a change in how late the pictures are seen that one picture follows: small
    // enough that a single late one moves the others little, and large enough to be with them in
    // half a second.
    constexpr double kFollowed = 0.25;

    // Two pictures in a row, with the ticks that the first one was held for between them, if any.
    const auto held = static_cast<std::uint64_t>(m_held);
    const bool adjacent = spans == m_spans && m_held < kMostTicks && (gap == 1 || gap == held + 1);
    const bool goes_on = several_ticks() && adjacent;

    m_ticks = spans && adjacent ? m_held + 1 : 1;
    m_held = 0;
    m_spans = spans;
    m_span = period * m_ticks;
    m_lag = goes_on ? m_lag + (shown - m_lag) * kFollowed : shown;
    m_start = due + duration_cast<steady_clock::duration>(m_lag);

    return adjacent;
}

bool PictureClock::hold() {
    // Another kind of picture has nothing to show after its tick.
    if (m_spans && m_held < kMostTicks) {
        ++m_held;
    }

    return continuing();
}

float PictureClock::alpha(steady_clock::time_point display) const {
    return tick_alpha(display, m_start, m_span, kLowLatencyLagTicks);
}

bool SplitClock::capture(
    bool split,
    std::uint64_t gap,
    steady_clock::time_point tick,
    duration<double> period,
    duration<double> late
) {
    const bool adjacent = split == m_split && gap == (m_held ? 2u : 1u);

    m_ticks = split && adjacent && m_held ? 2 : 1;
    m_held = false;
    m_split = split;
    m_span = period * m_ticks;
    m_start = tick;

    // program/vsync.cpp rebases a tick more than one period late to now. A two-tick picture
    // can still catch up. Keep its scheduled origin through both halves, even on a late loop.
    if (two_ticks() && late > period && late <= m_span) {
        m_start -= duration_cast<steady_clock::duration>(late);
    }

    return adjacent;
}

bool SplitClock::hold() {
    if (m_held) {
        *this = {};
    }

    m_held = m_split;
    return continuing();
}

float SplitClock::alpha(steady_clock::time_point display) const {
    return tick_alpha(display, m_start, m_span, kLowLatencyLagTicks);
}

bool frame_may_start(double cap, steady_clock::time_point due, steady_clock::time_point now) {
    // No cap, or no frame capped yet, lets every frame start; a sleep wakes up to a millisecond
    // late.
    return cap <= 0.0 || due.time_since_epoch().count() == 0
           || now + std::chrono::milliseconds(1) >= due;
}

double present_lead(double cost, double spread, double step) {
    // What a frame begun this much early still covers: the wake of a wait and the swap's own call.
    constexpr double kMargin = 0.0005;

    // Three spreads cover nearly every frame's cost, so the frame is ready before its time.
    return std::clamp(cost + 3.0 * spread + kMargin, 0.0, std::max(step, 0.0));
}

double tick_slip(double step, double period, double lag, double tick_work) {
    // Half a tick less the tick's own work is the latest the tick can still finish on time.
    return std::max(0.0, std::min({step, lag * period, 0.5 * period - tick_work}));
}

steady_clock::time_point cap_start(CapEdge edge, steady_clock::time_point due, double lead) {
    // A frame timed by its start, or the first capped frame, starts at the due time itself.
    if (edge == CapEdge::Start || due.time_since_epoch().count() == 0) {
        return due;
    }

    return due - duration_cast<steady_clock::duration>(duration<double>(lead));
}

}  // namespace openrac::frontend
