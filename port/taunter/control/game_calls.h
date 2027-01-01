// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's thread as the engine knows it: the one of the first call, whose alone the registry and
// the recordings are; and how much it asks for in a tick, for the log.

#pragma once

#include <atomic>
#include <cstdint>

namespace openrac::taunter {

// Watches the calls. Neither copyable nor movable.
class GameCalls {
public:
    // Returns whether this is the game's thread. The first time it is not, the log says so: the call is
    // then to do nothing. Any thread.
    [[nodiscard]] bool on_game_thread();
    // The same for a call that starts, changes or stops something, which is counted.
    [[nodiscard]] bool counted();

    // Ends a tick. The game's thread's, as is the next.
    void ticked();
    // Returns the most calls counted in one tick since the last time.
    std::uint32_t take_most();

private:
    std::atomic<const void*> m_thread{nullptr};  // What names the game's thread. Atomic.
    std::atomic<bool> m_said{false};             // True once the log has the wrong thread. Atomic.
    std::uint32_t m_in_tick = 0;                 // The calls of this tick. The game's thread's.
    std::uint32_t m_most = 0;                    // The most of one tick. The same.
};

}  // namespace openrac::taunter
