// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// When the whole mix stands still: the port's menu holds the game, or the game has run no tick for too
// long, as in a load or a hitch; the sound then waits for the picture.

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

namespace openrac::taunter {

// The hold, set on the game's thread and asked on the rendering one. Neither copyable nor movable;
// nothing here locks, waits, allocates or frees.
class Hold {
public:
    // Holds, or lets go: Engine::hold. Any thread.
    void set(bool held) noexcept { m_held.store(held, std::memory_order_relaxed); }

    // The game ran a tick. The game's thread's.
    void ticked() noexcept;
    // Returns how long the mix plays on after the last tick, in nanoseconds: longer for a slow game.
    [[nodiscard]] std::int64_t stall_ns() const noexcept;

    // Returns whether the next `frames` frames are held, and counts them then. A run that `repeats` is
    // never held for a slow tick. The rendering thread's.
    bool holds(std::size_t frames, bool repeats) noexcept;
    // Returns the frames held since the last call, in nanoseconds. Any thread.
    std::int64_t take_held_ns() noexcept;

private:
    // All atomic, each a number by itself.
    std::atomic<bool> m_held{false};  // set()'s.
    std::atomic<std::int64_t> m_last_tick{
        0
    };  // When the last tick was, by the steady clock; 0: none.
    std::atomic<std::int64_t> m_tick_ns{0};  // The time from tick to tick, averaged from 0.
    std::atomic<std::uint64_t> m_frames{0};  // The frames held, for take_held_ns().
};

}  // namespace openrac::taunter
