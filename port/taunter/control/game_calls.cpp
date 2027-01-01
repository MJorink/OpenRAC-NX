// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which thread calls, and how often (game_calls.h).

#include "taunter/control/game_calls.h"

#include <algorithm>
#include <utility>

#include "common/log.h"

namespace openrac::taunter {
namespace {

// Returns an address that is this thread's alone.
const void* thread_name() noexcept {
    static constinit thread_local char tls_name = 0;

    return &tls_name;
}

}  // namespace

bool GameCalls::on_game_thread() {
    const void* expected = nullptr;
    const void* const here = thread_name();

    // The first call's thread is the game's.
    if (m_thread.compare_exchange_strong(expected, here, std::memory_order_relaxed)
        || expected == here) {
        return true;
    }

    // Nothing in the port or the mods' interface does it (docs/taunter/PROGRESS.md); the registry would
    // break without a word.
    if (!m_said.exchange(true, std::memory_order_relaxed)) {
        log::warn("sound: a call from another thread than the game's; it does nothing");
    }

    return false;
}

bool GameCalls::counted() {
    const bool good = on_game_thread();

    // The count is this thread's.
    if (good) {
        ++m_in_tick;
    }

    return good;
}

void GameCalls::ticked() {
    m_most = std::max(m_most, std::exchange(m_in_tick, 0));
}

std::uint32_t GameCalls::take_most() {
    return std::exchange(m_most, 0);
}

}  // namespace openrac::taunter
