// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The port's own windowed option lists (Video, at the title and in the pause menu, and the mods'
// pause pages), which the mouse points at directly: the row under the pointer is selected at once,
// the first and the last shown row too, without moving the window. The wheel, the keys and a
// gamepad still scroll as before.

#pragma once

#include <array>
#include <cstdint>

namespace openrac::menu_mouse_rows {

struct State {
    // The windowed lists the port last ran: the pause Video page's, the title's Video page's, the
    // mod's pause page's.
    std::array<std::uint32_t, 3> lists{};
    // The list and the shown row the mouse selected, kept there until something else moves it.
    std::uint32_t held_list = 0;
    int held_row = -1;

    // Whether the list is one of the port's windowed lists.
    [[nodiscard]] bool knows(std::uint32_t list) const {
        // Each registered list.
        for (const std::uint32_t l : lists) {
            if (list != 0 && l == list) {
                return true;
            }
        }

        return false;
    }

    // Whether the window of `list` stays as it is with its cursor at `cursor`: the mouse put it
    // there and no Up or Down (`buttons`, the game's pad bits) was pressed since. Otherwise the
    // mouse lets it go and the window follows the cursor as before.
    bool keeps(std::uint32_t list, int cursor, std::uint32_t buttons) {
        // Another list, or none.
        if (list == 0 || held_list != list) {
            return false;
        }

        // The cursor moved, or the player stepped up or down: the window follows it again.
        if (cursor != held_row || (buttons & 0x5000u) != 0) {
            held_list = 0;
            held_row = -1;
            return false;
        }

        return true;
    }
};

// One state for the port and its built-in keyboard and mouse.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): shared state of the game's thread.
inline State state;

}  // namespace openrac::menu_mouse_rows
