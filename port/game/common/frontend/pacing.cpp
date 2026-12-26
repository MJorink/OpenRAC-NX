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

steady_clock::time_point shown_at(
    steady_clock::time_point now, double cost, double interval, steady_clock::time_point last_swap
) {
    const auto ready = now + duration_cast<steady_clock::duration>(duration<double>(cost));

    // Without a refresh to count from, the frame is shown when it is drawn.
    if (interval <= 0.0 || last_swap.time_since_epoch().count() == 0) {
        return ready;
    }

    const double since = duration<double>(ready - last_swap).count();
    const double n = std::max(1.0, std::ceil(since / interval));
    return last_swap + duration_cast<steady_clock::duration>(duration<double>(n * interval));
}

steady_clock::time_point between_limit(
    steady_clock::time_point next_tick,
    duration<double> period,
    double lag,
    double cost,
    double interval,
    steady_clock::time_point last_swap,
    double first_shown
) {
    if (lag > 0.0) {
        return next_tick + duration_cast<steady_clock::duration>(period * lag);
    }
    if (interval <= 0.0 || last_swap.time_since_epoch().count() == 0) {
        const double after = std::max(0.0, first_shown - std::max(interval, 0.0) / 2.0);
        return next_tick + duration_cast<steady_clock::duration>(duration<double>(after));
    }
    return std::max(next_tick, shown_at(next_tick, cost, interval, last_swap));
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

bool frame_may_start(double cap, steady_clock::time_point due, steady_clock::time_point now) {
    return cap <= 0.0 || due.time_since_epoch().count() == 0
           || now + std::chrono::milliseconds(1) >= due;
}

double present_lead(double cost, double spread, double step) {
    // What a frame begun this much early still covers: the wake of a wait and the swap's own call.
    constexpr double kMargin = 0.0005;
    return std::clamp(cost + 3.0 * spread + kMargin, 0.0, std::max(step, 0.0));
}

double tick_slip(double step, double period, double lag, double tick_work) {
    return std::max(0.0, std::min({step, lag * period, 0.5 * period - tick_work}));
}

steady_clock::time_point cap_start(CapEdge edge, steady_clock::time_point due, double lead) {
    if (edge == CapEdge::Start || due.time_since_epoch().count() == 0) {
        return due;
    }
    return due - duration_cast<steady_clock::duration>(duration<double>(lead));
}

steady_clock::duration tick_frame_tolerance(double cap, duration<double> tick_period, bool after_between) {
    const steady_clock::duration strict = std::chrono::milliseconds(1);
    if (cap <= 0.0 || after_between || tick_period.count() <= 0.0) {
        return strict;
    }
    const double step = 1.0 / cap;
    if (step > tick_period.count() + 0.00025) {
        return strict;  // a cap under the tick rate: it chooses the ticks drawn
    }
    return std::max(strict, duration_cast<steady_clock::duration>(duration<double>(step * 0.5)));
}

bool tick_frame_may_start(
    double cap,
    steady_clock::time_point due,
    steady_clock::time_point now,
    duration<double> tick_period,
    bool after_between
) {
    return cap <= 0.0 || due.time_since_epoch().count() == 0
           || now + tick_frame_tolerance(cap, tick_period, after_between) >= due;
}

steady_clock::duration picture_grace(double cap, duration<double> tick_period) {
    if (cap <= 0.0 || std::abs(1.0 / cap - tick_period.count()) > 0.00025) {
        return steady_clock::duration::zero();
    }
    return duration_cast<steady_clock::duration>(tick_period * 0.15);
}

steady_clock::duration cap_pull(double cap, duration<double> tick_period, steady_clock::duration early) {
    if (cap <= 0.0 || early <= steady_clock::duration::zero()
        || std::abs(1.0 / cap - tick_period.count()) > 0.00025) {
        return steady_clock::duration::zero();
    }
    const auto step = duration_cast<steady_clock::duration>(duration<double>(1.0 / cap));
    return std::clamp((early - step / 4) / 4, steady_clock::duration::zero(), step / 16);
}

}  // namespace openrac::frontend
