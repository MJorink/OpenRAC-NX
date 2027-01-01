// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The window's menu catalog as online settings. The window supplies current values and handles
// edits. The front end only sees the same option records as for voice and chat.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "game/common/menu_catalog.h"
#include "mpui/front/contract.h"

namespace openrac::frontend::debug_overlay {

// A stick panel has three percentages and two axis switches.
constexpr int kStickRows = 5;

// One live catalog value. A panel names its individual controls in label.
struct OnlineValue {
    bool shown = true;    // Hidden rows have no command.
    bool enabled = true;  // Disabled rows still explain themselves.
    bool on = false;      // Switch state.
    std::string value;    // A choice, in the window's words.
    std::string label;    // An entry's current name, when different from the catalog.
    int current = 0;      // A slider's current percentage.
    int minimum = 0;      // The lowest percentage.
    int maximum = 0;      // The highest percentage.
    int step = 0;         // A positive step identifies a slider.
};

// Reads the current window entry, or control number 'part' in a stick panel.
using ReadOnline = OnlineValue (*)(menu::Id id, int part);

// The rows and tab names lent to one frame on the window thread.
class OnlineSettings {
public:
    // Appends supported catalog entries to the game's tabs. The state borrows both lists until
    // the next call. 'where' is the window's desktop or touch mask.
    void fill(openrac_front_state& state, std::uint8_t where, ReadOnline read);

    // Checks that a command belongs to an enabled row in the current frame.
    [[nodiscard]] bool accepts(int id) const;

private:
    std::vector<openrac_front_option> m_rows;  // Includes the game's own online preferences.
    std::vector<const char*> m_tabs;           // Names owned by the game or m_names.
    // The window's tab names in capitals, as the game's own tabs are written.
    std::array<std::array<char, 48>, static_cast<std::size_t>(menu::Tab::Count)> m_names{};
};

// Reads a control of a stick panel from the selected player's bindings.
OnlineValue online_stick(menu::Id id, int part);

// Changes a stick control in the same file and player scope as the panel.
void change_online_stick(menu::Id id, int part, const openrac_front_command& command);

// Returns a slider position rounded to its nearest step, with both ends reachable.
int online_percent(const OnlineValue& value, float share);

}  // namespace openrac::frontend::debug_overlay
