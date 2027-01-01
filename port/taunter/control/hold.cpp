// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The hold's arithmetic (hold.h).

#include "taunter/control/hold.h"

#include <algorithm>
#include <chrono>

namespace openrac::taunter {
namespace {

// The mix plays on for at least this long without a tick: three ticks at 60 Hz, two and a half at 50. A
// slow frame plays on; a load or a hitch past this holds the sound.
constexpr std::int64_t kStallNs = 50'000'000;
// A longer time between ticks counts as this in the average, so that a load barely moves it.
constexpr std::int64_t kLongestTickNs = 250'000'000;

// Returns the steady clock's time.
std::int64_t now_ns() noexcept {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();

    return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
}

}  // namespace

void Hold::ticked() noexcept {
    const std::int64_t now = now_ns();
    const std::int64_t last = m_last_tick.exchange(now, std::memory_order_relaxed);

    // The first has none before it.
    if (last == 0) {
        return;
    }

    // Only the game's thread writes the average: a sixteenth of what is new moves it.
    const std::int64_t tick = std::min(now - last, kLongestTickNs);
    const std::int64_t average = m_tick_ns.load(std::memory_order_relaxed);

    m_tick_ns.store(average + (tick - average) / 16, std::memory_order_relaxed);
}

std::int64_t Hold::stall_ns() const noexcept {
    return std::max(kStallNs, 2 * m_tick_ns.load(std::memory_order_relaxed));
}

bool Hold::holds(std::size_t frames, bool repeats) noexcept {
    const std::int64_t last = m_last_tick.load(std::memory_order_relaxed);
    const bool stalled = !repeats && last != 0 && now_ns() - last > stall_ns();

    // Neither.
    if (!stalled && !m_held.load(std::memory_order_relaxed)) {
        return false;
    }

    m_frames.fetch_add(frames, std::memory_order_relaxed);

    return true;
}

std::int64_t Hold::take_held_ns() noexcept {
    const std::uint64_t frames = m_frames.exchange(0, std::memory_order_relaxed);

    return static_cast<std::int64_t>(frames * 1'000'000'000 / 48'000);
}

}  // namespace openrac::taunter
