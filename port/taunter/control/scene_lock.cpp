// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The numbers of the plan's chapter 13 (scene_lock.h). All of them are START VALUES.

#include "taunter/control/scene_lock.h"

#include <algorithm>
#include <cmath>

namespace openrac::taunter {
namespace {

constexpr double kSecondNs = 1e9;

// ---- The ticks ----

// The stretch of time the ticks' rate is measured over, and the fewest that say one.
constexpr std::int64_t kRateNs = 250'000'000;
constexpr std::int64_t kFewTicks = 5;
// A tick that took longer than this was held up; the picture does not glide for so long.
constexpr std::int64_t kLongestTick = 100'000'000;

// ---- The loop ----

// An error this small is left alone, and one up to the second is corrected so slowly that the pitch may
// move with it: by a thousandth, 1.7 cents.
constexpr double kQuiet = 0.005;
constexpr double kSmall = 0.015;
constexpr double kNudge = 0.001;
// A larger one is gone within about a second: by so much of the tempo at most, and more when the sound is
// far ahead, which is noticed sooner than sound that lags.
constexpr double kMostHaste = 0.05;
constexpr double kMostDelay = 0.10;
constexpr double kFarAhead = 0.1;
// The slowest and the fastest tempo.
constexpr double kSlowest = 0.4;
constexpr double kFastest = 1.10;
// How much the tempo moves a second; twice that while the error is large.
constexpr double kPace = 0.35;
constexpr double kUrgentPace = 0.70;
constexpr double kUrgent = 0.06;
// Back to the plain path after so long at nearly 1 with so small an error.
constexpr double kCalm = 2.0;
constexpr double kCalmError = 0.008;

}  // namespace

void TickLine::tick(std::int64_t index, std::int64_t time_ns) noexcept {
    // A save state, or the first.
    if (index != m_last + 1) {
        m_first = index;
    }

    m_last = index;
    m_first = std::max(m_first, index - static_cast<std::int64_t>(kKept) + 1);
    m_times[static_cast<std::size_t>(index) % kKept] = time_ns - m_held;
    fit();
}

void TickLine::fit() noexcept {
    const std::int64_t newest = time_of(m_last);
    std::int64_t first = m_last;

    // The ticks of the last quarter of a second.
    while (first > m_first && time_of(first - 1) >= newest - kRateNs) {
        --first;
    }

    m_rate = 0.0;

    // Too few for a line.
    if (m_last - first < kFewTicks) {
        return;
    }

    const double middle_tick = static_cast<double>(first + m_last) / 2.0;
    const double reach = static_cast<double>(m_last - first) / 2.0 + 1.0;
    // Those in the middle count more than those at the ends: else each late one tilts the line as it comes and
    // as it goes, and pairs of ticks do so all the time.
    const auto weight = [&](std::int64_t n) {
        const double from_middle = (static_cast<double>(n) - middle_tick) / reach;

        return 1.0 - from_middle * from_middle;
    };
    double weights = 0.0;
    double times = 0.0;

    // Their middle, by the newest one's time.
    for (std::int64_t n = first; n <= m_last; ++n) {
        weights += weight(n);
        times += weight(n) * static_cast<double>(time_of(n) - newest);
    }

    const double middle_time = times / weights;
    double together = 0.0;
    double spread = 0.0;

    // The straight line that has the least squares to them.
    for (std::int64_t n = first; n <= m_last; ++n) {
        const double tick = static_cast<double>(n) - middle_tick;

        together += weight(n) * tick * (static_cast<double>(time_of(n) - newest) - middle_time);
        spread += weight(n) * tick * tick;
    }

    // Many at one moment make none.
    if (together <= 0.0) {
        return;
    }

    m_rate = spread / together * kSecondNs;
    m_at_newest = middle_tick - middle_time * m_rate / kSecondNs;
}

double TickLine::ticks_at(std::int64_t time_ns) const noexcept {
    const auto first = static_cast<double>(m_first);

    // None yet, or nothing is known of that time.
    if (m_last < 0 || time_ns <= time_of(m_first)) {
        return first;
    }

    const auto passed = static_cast<double>(time_ns - time_of(m_last));

    // On the line; but the picture goes no further than to the tick after the last.
    if (m_rate > 0.0) {
        return std::clamp(
            m_at_newest + passed * m_rate / kSecondNs, first, static_cast<double>(m_last + 1)
        );
    }

    std::int64_t index = m_last;

    // From one tick to the next: the one that had run by then is one of the last few.
    while (index > m_first && time_of(index) > time_ns) {
        --index;
    }

    // As long as the one before it, or as it did take when that is known.
    std::int64_t step = kLongestTick;

    if (index < m_last) {
        step = time_of(index + 1) - time_of(index);
    } else if (index > m_first) {
        step = time_of(index) - time_of(index - 1);
    }

    step = std::clamp<std::int64_t>(step, 1'000'000, kLongestTick);

    return static_cast<double>(index)
           + std::min(
               1.0, static_cast<double>(time_ns - time_of(index)) / static_cast<double>(step)
           );
}

double TempoLoop::next(const Input& input) noexcept {
    const double off = std::abs(input.error);
    double correction = 0.0;

    // Without a clock it goes with the picture, and no error is known.
    if (!input.trusted || off <= kQuiet) {
        correction = 0.0;
    } else if (off <= kSmall) {
        correction = -std::copysign(kNudge, input.error);
    } else {
        correction = std::clamp(
            -input.error, input.error > kFarAhead ? -kMostDelay : -kMostHaste, kMostHaste
        );
    }

    const double target = std::clamp(input.rate + correction, kSlowest, kFastest);
    const double pace = input.trusted && off > kUrgent ? kUrgentPace : kPace;
    const double step = pace * input.seconds;

    m_tempo += std::clamp(target - m_tempo, -step, step);

    const bool nearly = std::abs(m_tempo - 1.0) <= kPlainTempo;

    // Off at once, back only when it is sure to last.
    m_calm = nearly && (off < kCalmError || !input.trusted) ? m_calm + input.seconds : 0.0;
    m_stretches = !nearly || (m_stretches && m_calm < kCalm);

    return m_tempo;
}

}  // namespace openrac::taunter
