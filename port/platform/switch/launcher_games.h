// SPDX-License-Identifier: GPL-3.0-or-later
// The games the launcher shows, in the order of its home screen. Each is a program of its own
// (games/openrac-<id>.nro): their code cannot be linked together, as they are built from
// decompilations that name their functions alike.
#pragma once
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "fixes.h"
#include "platform/switch/settings_rows.h"
#include "polaris/features/scene/switch_games.h"

namespace openrac::platform::launcher_games {

struct Game {
    std::string_view title;
    std::string_view artwork_query;  // what the search for its art starts with
    std::span<const std::uint8_t> icon;  // a PNG
    // What disc setup knows of it; null for a game that is not on the Switch yet.
    const scene::SwitchGame* setup = nullptr;
    std::vector<settings_rows::Row> rows;  // the settings that are its alone
    std::span<const fixes::Fix> fixes;     // and its fixes (port/game/<game>/differences.json)
};

const std::vector<Game>& games();

// fixes.h answers for one game at a time: this one from now on, its fixes at their defaults.
void use_fixes(const Game& game);

}  // namespace openrac::platform::launcher_games
