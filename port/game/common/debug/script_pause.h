// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Which FRAME+HELD actions of an OPENRAC_KEYS script a pause takes. A key is read a frame or more
// after it was sent, so the pause it starts can come later than the frame the script names. Pure
// logic, no input is sent here.

#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace openrac::frontend::script_pause {

// Returns the script frame whose held actions belong to a pause at window frame `at`: the earliest
// one up to it whose held actions no pause has begun, so pauses take the script's frames in order
// even when each comes late. Returns `at` when there is none. An action has `frame`, `held` (0: not
// a held one) and `done`.
template <typename Action>
std::uint64_t frame_of(const std::vector<Action>& script, std::uint64_t at) {
    std::uint64_t found = at;

    // Each held action up to the pause.
    for (const Action& action : script) {
        // Not a held action, or one for a later pause.
        if (action.held <= 0 || action.frame > at) {
            continue;
        }

        // A pause that sent one action of a frame was that frame's pause.
        const bool begun = std::any_of(script.begin(), script.end(), [&](const Action& other) {
            return other.held > 0 && other.frame == action.frame && other.done;
        });

        // The earliest frame still waiting for its pause.
        if (!begun) {
            found = std::min(found, action.frame);
        }
    }

    return found;
}

// Returns whether the script can go on only once the game does: the pause at window frame `at`,
// which takes the held actions of script frame `taken`, has none left, and an action without HELD
// waits for a later frame.
template <typename Action>
bool waits_for_the_game(const std::vector<Action>& script, std::uint64_t at, std::uint64_t taken) {
    const bool held_left = std::any_of(script.begin(), script.end(), [&](const Action& action) {
        return !action.done && action.held > 0 && action.frame == taken;
    });

    return !held_left && std::any_of(script.begin(), script.end(), [&](const Action& action) {
        return !action.done && action.held == 0 && action.frame > at;
    });
}

}  // namespace openrac::frontend::script_pause
