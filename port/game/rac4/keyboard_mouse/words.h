// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's Controls tab. A row names the key the player binds, so the help covers all the
// places that use it, even when the player opens the tab from the title screen.
//
// On foot the camera changes the shoulder buttons (seen in game code: func_005256E0,
// func_004908D0, func_00534C40, func_0053B578 and func_004A7B60). Quick Select reads a tap and
// a hold separately (seen in game code: func_004A6AD8). The Hovership reads Square or R2 for
// lift and Cross or L2 to descend (seen in game code: func_L05_00466298). Both seats can fire
// (seen in game code: func_L01_004E90D0 and func_L05_00468CA8).
//
// The keys reach those buttons through strafe_buttons.hpp and places.hpp. The mouse points the
// wheel only on Triangle. The menu keys also give orders in play (keyboard_mouse.cpp, bot_orders).

#pragma once

#include "game/common/mods.h"

namespace kbm4 {

// The English labels and help for every key the shared manifest offers in Deadlocked.
inline constexpr openrac::mods::SettingText kControls[] = {
    {"move_forward", "Move forward", "Run forward on foot or drive forward in a vehicle."},
    {"move_back", "Move back", "Move backward on foot or reverse in a vehicle."},
    {"move_left", "Move left", "Move or steer left. While strafing, sidestep left."},
    {"move_right", "Move right", "Move or steer right. While strafing, sidestep right."},
    {"walk", "Walk (hold)", "Hold while moving to slow down. Set your pace with Walk speed."},
    {"jump",
     "Jump / descend",
     "Jump on foot or on the Hoverbike. Hold to lower the Hovership. Confirms in menus."},
    {"crouch",
     "Weapon wheel / crouch",
     "Hold for Quick Select in lock-strafe or first person (R2). In third person, crouch (R1). "
     "In a vehicle this key presses Square. Hold it to climb in the Hovership."},
    {"fire", "Fire weapon", "Shoot your weapon or fire the vehicle's guns, including as gunner."},
    {"wrench", "Swing wrench / climb", "Swing your wrench. In the Hovership, hold to climb."},
    {"strafe",
     "Strafe in third person",
     "Hold to move sideways while facing forward (L2). In lock-strafe and first person you "
     "already strafe. This key has no effect in vehicles."},
    {"aim",
     "Aim (hold)",
     "Hold to aim over your shoulder in lock-strafe (L2). In third person it uses L1. In first "
     "person, hold to use the Fusion Rifle scope (L2)."},
    {"r2",
     "Quick Select / climb",
     "Hold R2 for the weapon wheel in lock-strafe or first person. In third person, hold to "
     "strafe. In the Hovership, hold to climb."},
    {"quick_select",
     "Weapon wheel (hold)",
     "Hold to open Quick Select, point the mouse at a weapon, then release to equip it. "
     "Tap to switch weapons."},
    {"weapon_next", "Next weapon", "On foot, cycle forward through your Quick Select weapons."},
    {"weapon_prev", "Previous weapon", "On foot, cycle back through your Quick Select weapons."},
    {"weapon_1", "Weapon 1", "Equip the weapon in Quick Select slot 1 on foot."},
    {"weapon_2", "Weapon 2", "Equip the weapon in Quick Select slot 2 on foot."},
    {"weapon_3", "Weapon 3", "Equip the weapon in Quick Select slot 3 on foot."},
    {"weapon_4", "Weapon 4", "Equip the weapon in Quick Select slot 4 on foot."},
    {"weapon_5", "Weapon 5", "Equip the weapon in Quick Select slot 5 on foot."},
    {"weapon_6", "Weapon 6", "Equip the weapon in Quick Select slot 6 on foot."},
    {"weapon_7", "Weapon 7", "Equip the weapon in Quick Select slot 7 on foot."},
    {"weapon_8", "Weapon 8", "Equip the weapon in Quick Select slot 8 on foot."},
    {"first_person",
     "Look / aim (hold)",
     "Hold to look over your shoulder in lock-strafe (L2), aim in third person (L1) or use "
     "the scope in first person (L2). In a vehicle it presses L1."},
    {"camera_reset", "Camera reset (unused)", "Deadlocked has no camera reset key."},
    {"map", "Map", "Press Select to open or close the map."},
    {"pause", "Pause / back", "Pause the game, go back in menus or skip a cutscene."},
    {"menu_confirm",
     "Confirm",
     "Choose the highlighted item or accept a prompt. Also skips scenes."},
    {"menu_back", "Back", "Cancel or leave a menu. Also skips scenes."},
    {"menu_up", "Up / bot command", "Move up in menus. In play the key gives the D-pad up order."},
    {"menu_down",
     "Down / bot command",
     "Move down in menus. In play the key gives the D-pad down order."},
    {"menu_left",
     "Left / bot command",
     "Move left in menus. In play the key gives the D-pad left order."},
    {"menu_right",
     "Right / bot command",
     "Move right in menus. In play the key gives the D-pad right order."},
    {"menu_circle", "Menu action (Circle)", "Use the extra action marked with Circle."},
    {"menu_page_prev", "Previous tab", "Go to the previous tab or page in a menu (L2)."},
    {"menu_page_next", "Next tab", "Go to the next tab or page in a menu (R2)."},
};

}  // namespace kbm4
