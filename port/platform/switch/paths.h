// SPDX-License-Identifier: GPL-3.0-or-later
// Where the Switch port keeps its programs and data on the SD card. The launcher
// (OpenRAC-NX.nro) is a program of its own; each game is another, which the launcher starts.
#pragma once

namespace openrac::platform::switch_paths {
inline constexpr const char* kHome = "sdmc:/switch/openrac";
inline constexpr const char* kGames = "sdmc:/switch/openrac/games";
inline constexpr const char* kLauncher = "sdmc:/switch/openrac/OpenRAC-NX.nro";
inline constexpr const char* kGameSuffix = ".nro";  // openrac-<id>.nro
inline constexpr const char* kData = "sdmc:/switch/openrac/data";
inline constexpr const char* kSettings = "sdmc:/switch/openrac/settings";  // shared.ini, <id>.ini
inline constexpr const char* kCards = "sdmc:/switch/openrac/memcard";
inline constexpr const char* kArtwork = "sdmc:/switch/openrac/artwork";

// A game opened without arguments, from Homebrew Menu: the launcher starts next, once this program
// ends. Without a launcher on the card, says where it goes.
void open_launcher();
}
