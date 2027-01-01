// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// From noisy positions to a smooth clock. What a system says about a device's position jumps about by
// milliseconds; whoever keeps a picture and a recording together needs a line that goes on evenly, never
// back, and is right in the long run.

#pragma once

#include <atomic>
#include <cstdint>

#include "taunter/output/device.h"

namespace openrac::taunter {

// A line through positions, frames over time. One thread observes, any thread reads; nothing in it locks,
// waits, allocates or frees.
//
// Between two observations it goes on at the pace of the last ones. A new one does not move it: it only
// bends it towards what was observed, so that no frame is told twice or left out.
class SmoothClock {
public:
    // Starts anew at `position`, the first of a new device.
    void restart(const DevicePosition& position) noexcept;
    // Takes another position, later than the last, at `now_ns`: the line bends there, since up to then it
    // may have been read.
    void observe(const DevicePosition& position, std::int64_t now_ns) noexcept;

    // Returns the frame at `time_ns`, with its fraction. For times that grow it never goes back.
    [[nodiscard]] double frame_at(std::int64_t time_ns) const noexcept;

    // Returns by which share it goes faster than 48,000 frames a second, as far as it has learned.
    [[nodiscard]] double drift() const noexcept { return m_drift.load(std::memory_order_relaxed); }

private:
    // A piece of the line, whole for whoever reads it.
    struct Piece {
        double frame = 0.0;        // The frame at `time_ns`.
        std::int64_t time_ns = 0;  // Where the piece begins.
        double pace = 0.0;         // Frames a nanosecond.
    };

    // Reads and writes the piece as PositionSlot does.
    [[nodiscard]] Piece piece() const noexcept;
    void put(const Piece& piece) noexcept;

    std::int64_t m_started_ns = 0;  // The first position's time. The observer's.
    std::int64_t m_seen_ns = 0;     // The last one's. The same.
    // How much faster than 48,000 a second it goes, learned. The observer writes it, any thread reads it.
    std::atomic<double> m_drift{0.0};

    std::atomic<std::uint32_t> m_version{0};  // As PositionSlot's; then the piece's parts.
    std::atomic<double> m_frame{0.0};
    std::atomic<std::int64_t> m_time{0};
    std::atomic<double> m_pace{0.0};
};

// What is heard now: the frame that leaves the speaker, from what a device says.
//
// observe() is one thread's, the mixer's; the rest is for any.
class HeardClock {
public:
    // Takes the device's newest `position`, in the engine's frames, at `now_ns`; the same one twice is one.
    // `handed` is the frame up to which the device has been given sound. A position that cannot be is
    // thrown away: later than what the device was given, or a second or more behind it. One before the last,
    // or far from the line, is believed only when the next ones say the same.
    void observe(const DevicePosition& position, std::int64_t handed, std::int64_t now_ns) noexcept;
    // A new device: its first position starts the clock afresh.
    void restart() noexcept;

    // Returns the frame heard at `time_ns`; it does not go back while the clock is good().
    [[nodiscard]] double frame_at(std::int64_t time_ns) const noexcept {
        return m_line.frame_at(time_ns);
    }

    // Returns how far to trust it: None until the first good position, and when none came for long.
    [[nodiscard]] Trust trust() const noexcept { return m_trust.load(std::memory_order_acquire); }

    // Returns by which share the device's clock is faster than time, as far as it is known.
    [[nodiscard]] double drift() const noexcept { return m_line.drift(); }

    // Returns the seconds from a frame's being given to the device to its being heard, smoothed.
    [[nodiscard]] double device_seconds() const noexcept {
        return m_delay.load(std::memory_order_relaxed);
    }

private:
    SmoothClock m_line;                       // The line.
    std::atomic<Trust> m_trust{Trust::None};  // How far to trust it.
    std::atomic<double> m_delay{0.0};         // device_seconds().
    DevicePosition m_last;                    // The last one taken. The observer's, as the rest.
    std::int64_t m_odd = 0;                   // How many in a row were far from the line.
    std::int64_t m_good_ns = 0;               // When the last good one came.
};

}  // namespace openrac::taunter
