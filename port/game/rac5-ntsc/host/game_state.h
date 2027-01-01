/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where Size Matters keeps what the port reads of a running game: the module loaded, its mode,
 * the player and the settings (tools.c, options.c, touch.c, camera_look.c). */
#ifndef OPENRAC_RAC5_GAME_STATE_H
#define OPENRAC_RAC5_GAME_STATE_H

#include <stdint.h>

#include "openrac/guest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The modules by number: the front end, the first and the last level. Those for two players have
 * less than the others: no weapons to choose, no pause pages with pictures, no scenes. */
enum {
    RAC5_MODULE_MENU = 0,
    RAC5_MODULE_FIRST = 1,
    RAC5_MODULE_TWO_FIRST = 16, /* the levels for two players, and the menu before them */
    RAC5_MODULE_TWO_LAST = 20,
    RAC5_MODULE_LAST = 24
};

/* What openrac_game_mode says (tools.c). The game's own numbers, but for its play (4), which the
 * window knows as 0, and a scene that the port tells apart from it. */
enum {
    RAC5_MODE_PLAY = 0,
    RAC5_MODE_SCENE = 2, /* a film, or play with a camera that a scene has placed */
    RAC5_MODE_UPGRADE = 5,
    RAC5_MODE_PAUSE = 6,
    RAC5_MODE_LEAVING = 7,
    RAC5_MODE_STARTING = 100, /* a level without a mode or a picture yet */
    RAC5_MODE_MENU            /* the front end */
};

/* The settings and the state of the game, in the executable's memory: g_McpGlobals + 0x3C0. The
 * front end makes them, and every level goes on with them (seen in game code: FRONTEND 0x002F80,
 * LEVEL_01 0x0270C8). */
#define RAC5_SETTINGS 0x01F4AB00u
#define RAC5_SETTINGS_MADE 0x00u   /* a byte: 1 once they are made */
#define RAC5_SETTINGS_LAYOUT 0x24u /* the layout of the buttons, 0 to 2 */
#define RAC5_SETTINGS_BOLTS 0x1C68u

/* The layout in which the hero always strafes and the shoulder buttons change places. */
#define RAC5_LAYOUT_STRAFE 2

/* The menus of the pause mode: the page that is shown (seen in game code: LEVEL_01 0x0BBD48), and
 * some of them. The Quick Select over the play is one, and the vendors have two. */
#define RAC5_MENU_PAGE RAC5_LEVEL_DATA(0x00328A40u)

enum {
    RAC5_PAGE_QUICK_SELECT = 1,
    RAC5_PAGE_WEAPONS = 4,
    RAC5_PAGE_GADGETS = 5,
    RAC5_PAGE_VENDOR = 9,
    RAC5_PAGE_QUICK_SLOTS = 10, /* what the Quick Select holds */
    RAC5_PAGE_VENDOR_LATE = 18
};

/* Whether a level's module is loaded and has its place. */
int rac5_in_level(void);

/* Whether that level is for two players, or their menu. */
int rac5_level_for_two(void);

/* The mode of the module that is loaded (above). 0 between two modules, and `mode` as it was. */
int rac5_mode(uint32_t* mode);

/* The Quick Select's slots. */
#define RAC5_QUICK_SELECT_SLOTS 8

/* What the Quick Select holds, 0 for an empty slot, and the item in the hero's hand. 0 when he is
 * not in play (touch.c). */
int rac5_quick_select(int32_t slots[RAC5_QUICK_SELECT_SLOTS], int32_t* held);

/* The hero takes `item` in his hand, as from the Quick Select. 0 when he may not now. */
int rac5_equip(int32_t item);

/* The on-screen pad's question where the game is (touch.c). */
void rac5_touch_install(void);

/* From the start (entry.c): the port's calls that ask the game about itself. */
void rac5_tools_install(void);

/* From the start too: the game's options are remembered between runs (options.c). */
void rac5_options_install(void);

#ifdef __cplusplus
}
#endif

#endif
