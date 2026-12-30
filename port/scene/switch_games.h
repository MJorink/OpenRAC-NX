// SPDX-License-Identifier: GPL-3.0-or-later
// The games the Switch port sets up from the player's own disc: what disc setup (iso_setup.cpp),
// the launcher and the host checks know of each.
#pragma once
#include <span>
#include <string_view>
namespace openrac::scene {
struct SwitchGame {
    std::string_view id;      // the build's game id (openrac_game.id) and assets::Version::id
    std::string_view game;    // the disc's family: iso_data/<game>, the manifests' "game"
    std::string_view key;     // the levels' folder, port/<key>
    std::string_view disc;    // the disc as the launcher names it
    std::string_view region;  // and in short: "your PAL ISO"
    std::string_view title;     // the launcher's banner, and what its artwork search looks for
    std::string_view subtitle;  // parts split at '|'
    int manifest_format;      // the PC export's format, as extractor/port.py writes it
    unsigned normal_table;    // the executable's table the terrain is lit by
    std::span<const int> levels;  // in the order they are prepared, the first two needed to start
};
inline constexpr int kRac1PalLevels[] = {99,0,98,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18};
// 95 to 98 are the flights to a planet.
inline constexpr int kRac2NtscLevels[] = {0,98,97,96,95,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,22,23,24,25,26,30};
inline constexpr SwitchGame kSwitchGames[] = {
    {"rac1-pal","rac1","pal","PAL v2.00  ·  SCES_509.16","PAL",
        "Ratchet & Clank","Native Switch port  |  Europe / Australia v2.00",4,0x165600,kRac1PalLevels},
    {"rac2-ntsc","rac2","ntsc","NTSC-U v1.01  ·  SCUS_972.68","NTSC-U",
        "Going Commando","Native Switch port  |  North America v1.01",22,0x238f00,kRac2NtscLevels},
};
// Null for a game whose levels only the PC export makes so far.
constexpr const SwitchGame* switch_game(std::string_view id) {
    for (const auto& g : kSwitchGames) if (g.id == id) return &g;
    return nullptr;
}
}
