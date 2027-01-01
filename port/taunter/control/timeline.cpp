// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The line's arithmetic (timeline.h), in whole numbers so that it is as exact after a day.

#include "taunter/control/timeline.h"

#include <algorithm>
#include <chrono>

namespace openrac::taunter {
namespace {

// 48,000 frames are 1,000,000,000 ns: 6 frames are 125,000 ns.
constexpr std::int64_t kFrames = 6;
constexpr std::int64_t kNanoseconds = 125'000;

// Returns `value` divided by `by`, rounded down, below 0 too.
std::int64_t floor_div(std::int64_t value, std::int64_t by) noexcept {
    return value / by - (value % by < 0 ? 1 : 0);
}

// Returns when `frame` is on a line that begins at 0: the first nanosecond of it.
std::int64_t time_of(std::int64_t frame) noexcept {
    return -floor_div(-frame * kNanoseconds, kFrames);
}

}  // namespace

std::int64_t Timeline::steady_ns() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

void Timeline::follow(std::int64_t frame, std::int64_t time_ns) noexcept {
    m_start_ns.store(time_ns - time_of(frame), std::memory_order_relaxed);
}

std::int64_t Timeline::playing(std::int64_t start_ns) const noexcept {
    const std::int64_t since = m_clock() - start_ns;
    // The whole steps apart, so that no number of years is too large to multiply.
    const std::int64_t steps = floor_div(since, kNanoseconds);

    return steps * kFrames + (since - steps * kNanoseconds) * kFrames / kNanoseconds;
}

std::int64_t Timeline::frame_now(std::int64_t mixed_to) const noexcept {
    const std::int64_t start = m_start_ns.load(std::memory_order_relaxed);

    // Nothing to go by: the next quantum.
    if (start == kNoClock) {
        return mixed_to;
    }

    return playing(start) + m_ring.load(std::memory_order_relaxed) + kQuantumFrames;
}

std::int64_t Timeline::next_due(std::int64_t mixed_to) const noexcept {
    // The frame after the one at which the ring is just full enough.
    return m_start_ns.load(std::memory_order_relaxed)
           + time_of(mixed_to - m_ring.load(std::memory_order_relaxed) + 1);
}

std::int64_t Timeline::quanta_due(std::int64_t mixed_to) noexcept {
    std::int64_t start = m_start_ns.load(std::memory_order_relaxed);

    // Whoever asks for the frames says when.
    if (start == kNoClock) {
        return 0;
    }

    const std::int64_t ring = m_ring.load(std::memory_order_relaxed);
    const std::int64_t behind = playing(start) + ring - mixed_to;

    // Too late to be heard: rather than all of it at once, it goes on from here. A line the output
    // has drawn meanwhile is newer than this one and stays.
    if (behind > kMostBehind) {
        m_start_ns.compare_exchange_strong(
            start, m_clock() - time_of(mixed_to - ring), std::memory_order_relaxed
        );
        return 0;
    }

    return std::max<std::int64_t>(0, (behind + kQuantumFrames - 1) / kQuantumFrames);
}

}  // namespace openrac::taunter
