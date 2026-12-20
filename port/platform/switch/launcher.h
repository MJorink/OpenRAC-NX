// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace openrac::platform {
int switch_launcher();
void switch_update_console();

// A step (by = 1 or -1) of a row of the launcher's Display or Gameplay page, as Left/Right does
// it there; not saved. The in-game Video page (video_page.cpp) steps its rows through this, so
// both menus change a setting alike. Rows are the pages' own (launcher.cpp: kDisplay, kGameplay).
inline constexpr int kLauncherDisplayTab = 1;
inline constexpr int kLauncherGameplayTab = 3;
void switch_launcher_change(int tab, int row, int by);
}
