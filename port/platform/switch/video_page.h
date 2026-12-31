// SPDX-License-Identifier: GPL-3.0-or-later
// The rows of the game's own Video options page on the Switch (options_menu.h, page_rows), in the
// title menu's Options and the pause menu's. Elsewhere those rows come from the desktop's in-game
// menu (debug/menu_items.cpp), which the Switch build leaves out. The steps are the launcher's own
// (settings_rows.h), so both menus change a setting the same way; the values are written for the
// game's narrow page and font.
#pragma once

#include <string>

namespace openrac::platform::switch_video_page {

int rows();
std::string label(int row);
std::string value(int row);
// A step (by = 1 or -1) of the row's setting; options_menu saves and applies it.
void step(int row, int by);

}  // namespace openrac::platform::switch_video_page
