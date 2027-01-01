// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The smooth clock's arithmetic (clock.h).

#include "taunter/output/clock.h"

#include <algorithm>
#include <cmath>

namespace openrac::taunter {
namespace {

// 48,000 frames a second, in frames a nanosecond.
constexpr double kPace = 48'000.0 / 1e9;
constexpr double kSecondNs = 1e9;
// How long the line takes to get to what is observed, to within 1/e: shorter in the first second, in which
// it does not know where it is, and longer later, so that the noise evens out. START VALUES.
constexpr double kQuick = 0.3;
constexpr double kSlow = 1.5;
// How fast it learns that a device's own clock is off, and by how much one can be: a percent
// is far more than any crystal's. START VALUES.
constexpr double kLearning = 0.02;
constexpr double kMostDrift = 0.01;
// How much faster than time the line may run to catch up. It may stand still, never go back.
constexpr double kMostHaste = 4.0;

// A position this far from the line is not believed at once, only when the next ones say the same: 100 ms.
constexpr double kFarFrames = 4'800.0;
constexpr std::int64_t kFarTimes = 4;
// A delay longer than this is none: 1 s.
constexpr std::int64_t kMostDelay = 48'000;
// A frame or two past what was given is rounding; more cannot be.
constexpr std::int64_t kRounding = 96;
// Without a good position for so long the clock is not trusted.
constexpr std::int64_t kLostNs = 2'000'000'000;

}  // namespace

// ---- The line ----

SmoothClock::Piece SmoothClock::piece() const noexcept {
    // Again when it was written meanwhile.
    while (true) {
        const std::uint32_t version = m_version.load(std::memory_order_acquire);
        const Piece piece{
            m_frame.load(std::memory_order_acquire),
            m_time.load(std::memory_order_acquire),
            m_pace.load(std::memory_order_acquire),
        };

        if ((version & 1) == 0 && m_version.load(std::memory_order_relaxed) == version) {
            return piece;
        }
    }
}

void SmoothClock::put(const Piece& piece) noexcept {
    const std::uint32_t version = m_version.load(std::memory_order_relaxed);

    m_version.store(version + 1, std::memory_order_relaxed);
    m_frame.store(piece.frame, std::memory_order_release);
    m_time.store(piece.time_ns, std::memory_order_release);
    m_pace.store(piece.pace, std::memory_order_release);
    m_version.store(version + 2, std::memory_order_release);
}

void SmoothClock::restart(const DevicePosition& position) noexcept {
    m_started_ns = position.time_ns;
    m_seen_ns = position.time_ns;
    m_drift.store(0.0, std::memory_order_relaxed);
    put({static_cast<double>(position.frame), position.time_ns, kPace});
}

void SmoothClock::observe(const DevicePosition& position, std::int64_t now_ns) noexcept {
    // An old one.
    if (position.time_ns <= m_seen_ns) {
        return;
    }

    const double passed = static_cast<double>(position.time_ns - m_seen_ns) / kSecondNs;
    const double age = static_cast<double>(position.time_ns - m_started_ns) / kSecondNs;
    // How far it is off, in seconds; above 0 the line is behind.
    const double off =
        (static_cast<double>(position.frame) - frame_at(position.time_ns)) / 48'000.0;
    const double within = std::clamp(age, kQuick, kSlow);

    // Once it is about right, what stays wrong is the device's clock.
    if (age > kSlow) {
        m_drift.store(
            std::clamp(drift() + off * passed * kLearning, -kMostDrift, kMostDrift),
            std::memory_order_relaxed
        );
    }

    m_seen_ns = position.time_ns;
    put(
        {frame_at(now_ns),
         now_ns,
         kPace * std::clamp(1.0 + drift() + off / within, 0.0, kMostHaste)}
    );
}

double SmoothClock::frame_at(std::int64_t time_ns) const noexcept {
    const Piece now = piece();

    return now.frame + static_cast<double>(time_ns - now.time_ns) * now.pace;
}

// ---- What is heard ----

void HeardClock::restart() noexcept {
    m_trust.store(Trust::None, std::memory_order_release);
    m_last = {};
    m_odd = 0;
}

void HeardClock::observe(
    const DevicePosition& position, std::int64_t handed, std::int64_t now_ns
) noexcept {
    const bool running = trust() != Trust::None;

    // It has said nothing for long: nobody is to go by it any more.
    if (running && now_ns - m_good_ns > kLostNs) {
        restart();
        return;
    }

    const std::int64_t behind = handed - position.frame;
    const bool can_be = position.trust != Trust::None && position.time_ns > m_last.time_ns
                        && behind >= -kRounding && behind <= kMostDelay;

    if (!can_be) {
        return;
    }

    // Another way of knowing it is another clock: a system that speaks after all, or not any more.
    if (!running || position.trust != trust()) {
        m_line.restart(position);
    } else {
        const double off = static_cast<double>(position.frame) - m_line.frame_at(position.time_ns);

        const bool odd = std::abs(off) > kFarFrames || position.frame < m_last.frame;

        // One that jumps, or goes back, and the next is right again: it was none. Several in a row are a
        // device that has changed, or did not get its sound in time.
        if (odd && ++m_odd < kFarTimes) {
            return;
        }

        m_line.observe(position, now_ns);
    }

    m_odd = 0;
    m_last = position;
    m_good_ns = now_ns;
    const double delay = (static_cast<double>(handed) - m_line.frame_at(now_ns)) / 48'000.0;
    const double before = m_delay.load(std::memory_order_relaxed);

    // It goes up and down with each request; the middle of the last few dozen says more.
    m_delay.store(running ? before + (delay - before) * 0.03 : delay, std::memory_order_relaxed);
    m_trust.store(position.trust, std::memory_order_release);
}

}  // namespace openrac::taunter
