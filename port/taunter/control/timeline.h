// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// From the time of day to the frames of the mix. The output says which frame it is at and when;
// from that, a sender learns the frame at which a command it sends now is to act, and the mixer how
// far it is to have mixed. Both go by the one line, and the first is a quantum past the second: so
// a command always lands in what is not mixed yet, and what it does is heard the same time after it
// was sent, whenever the device asks for its sound and whenever the mixer wakes.
//
// How long that is: the ring's frames and a quantum, 14 ms and 5 ms (the plan's chapter 12), from
// the call to the frame's leaving the ring. What the device adds after it is the device's.
//
// Without a clock a command acts at the next quantum, whenever that is. So it is in a repeatable
// run, whose quantum is a tick, and with an output that mixes nothing ahead.

#pragma once

#include <atomic>
#include <cstdint>
#include <limits>

namespace openrac::taunter {

// The frames mixed at a time: 5 ms.
constexpr std::int64_t kQuantumFrames = 240;
// The frames the ring holds ahead of the device: 14 ms. START VALUE; a device that needs more gets
// it.
constexpr std::int64_t kRingFrames = 672;
// How far the mixer may be behind before it gives up catching up, in frames: 200 ms. It is that
// late only after the computer has slept or the program was stopped, and what was to be heard then
// is not. START VALUE.
constexpr std::int64_t kMostBehind = 9600;

// The line through the output's positions. One line for the program's one output.
//
// Neither copyable nor movable. Any thread may read it; follow(), stop() and set_ring() are the
// output's. Nothing in it locks, waits, allocates or frees.
class Timeline {
public:
    // Returns the time in nanoseconds of a clock that never goes back.
    using Clock = std::int64_t (*)() noexcept;

    // Reads the time from `clock`: the steady clock, but for tests.
    explicit Timeline(Clock clock = &steady_ns) noexcept : m_clock(clock) {}

    Timeline(const Timeline&) = delete;
    Timeline& operator=(const Timeline&) = delete;

    // ---- The output's ----

    // Follows a clock from now on: at `time_ns` the frame `frame` leaves the ring, counted as the
    // mixer counts, and 48,000 more each second. Between two calls it goes on by itself, also when
    // the output has gone. It takes a position as it is: a smooth one makes a smooth line.
    void follow(std::int64_t frame, std::int64_t time_ns) noexcept;

    // Has no clock from now on, as in the beginning.
    void stop() noexcept { m_start_ns.store(kNoClock, std::memory_order_relaxed); }

    // Sets how many frames the ring holds ahead.
    void set_ring(std::int64_t frames) noexcept { m_ring.store(frames, std::memory_order_relaxed); }

    // Returns the time by the line's clock.
    [[nodiscard]] std::int64_t time_ns() const noexcept { return m_clock(); }

    // Returns whether there is a line.
    [[nodiscard]] bool running() const noexcept {
        return m_start_ns.load(std::memory_order_relaxed) != kNoClock;
    }

    // Returns the frame that leaves the ring now. There must be a line.
    [[nodiscard]] std::int64_t leaving() const noexcept {
        return playing(m_start_ns.load(std::memory_order_relaxed));
    }

    // ---- The senders' ----

    // Returns the frame at which a command sent now is to act; `mixed_to`, how far the mixer has
    // come, when there is no clock.
    [[nodiscard]] std::int64_t frame_now(std::int64_t mixed_to) const noexcept;

    // ---- The mixer's ----

    // Returns how many whole quanta the mixer, which has come to `mixed_to`, is to mix now; 0
    // without a clock. When it is more than kMostBehind behind it is told 0, and the line goes on
    // from where it is.
    [[nodiscard]] std::int64_t quanta_due(std::int64_t mixed_to) noexcept;
    // Returns the time from which on there is one, for a mixer that has come to `mixed_to`. There must be
    // a line.
    [[nodiscard]] std::int64_t next_due(std::int64_t mixed_to) const noexcept;

private:
    // No clock.
    static constexpr std::int64_t kNoClock = std::numeric_limits<std::int64_t>::min();

    // Returns the steady clock's time.
    static std::int64_t steady_ns() noexcept;
    // Returns the frame that leaves the ring now, on the line whose frame 0 was at `start_ns`.
    [[nodiscard]] std::int64_t playing(std::int64_t start_ns) const noexcept;

    const Clock m_clock;  // Tells the time.
    // When frame 0 was, in nanoseconds: the line's one number, since its slope is known. Atomic,
    // and alone: nothing else is read by it.
    std::atomic<std::int64_t> m_start_ns{kNoClock};
    std::atomic<std::int64_t> m_ring{kRingFrames};  // The ring's frames. Atomic, as the line.
};

}  // namespace openrac::taunter
