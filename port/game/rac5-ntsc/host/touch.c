/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where Size Matters is, for the on-screen pad and the keyboard and mouse (game_host.h,
 * openrac_game_touch), and its Quick Select for the weapon keys. All but rac5_equip only read. */
#include <stddef.h>

#include "draw.h"
#include "game_protos.h"
#include "game_state.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rad.h"

/* The modules whose hero is not on foot. */
#define LEVEL_GIANT_CLANK_METALIS 15
#define LEVEL_GIANT_CLANK_CHALLAX 21
#define LEVEL_SKYBOARD_KALIDON 22
#define LEVEL_SKYBOARD_CHALLAX 23

/* The first player: the weapon in his hand and the one that he takes next (seen in game code:
 * LEVEL_01 0x023B90). */
#define HERO RAC5_LEVEL_DATA(0x00235140u)
#define HERO_ITEM 0x9A0u

/* The Quick Select's eight items in the settings (seen in game code: LEVEL_01 0x0CA040). */
#define QUICK_SELECT (RAC5_SETTINGS + 0x864u)

/* The context in play of level `level`. */
static const char* play_context(int level) {
    /* The levels that are played in another way. */
    switch (level) {
        case LEVEL_GIANT_CLANK_METALIS:
        case LEVEL_GIANT_CLANK_CHALLAX:
            return "giant_clank";
        case LEVEL_SKYBOARD_KALIDON:
        case LEVEL_SKYBOARD_CHALLAX:
            return "hoverboard";
        default:
            break;
    }

    /* In this layout he always strafes, and the shoulder buttons have other jobs. */
    return GREF(int32_t, RAC5_SETTINGS + RAC5_SETTINGS_LAYOUT) == RAC5_LAYOUT_STRAFE ? "foot_strafe"
                                                                                     : "foot";
}

/* The context of the pause mode. */
static const char* menu_context(int level) {
    /* What is up over the level. */
    switch (GREF(int32_t, RAC5_MENU_PAGE)) {
        /* The play goes on around it. */
        case RAC5_PAGE_QUICK_SELECT:
            return play_context(level);
        case RAC5_PAGE_VENDOR:
        case RAC5_PAGE_VENDOR_LATE:
            return "vendor";
        default:
            return "menu";
    }
}

/* Sets `*context` to the on-screen pad's context. No hints: returns 0. */
static int touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]) {
    const int module = openrac_game_loaded_overlay();
    uint32_t mode = RAC5_MODE_STARTING;

    (void)hints;
    *context = "cutscene";

    /* Between two modules, or before the front end has made its settings. */
    if (module < RAC5_MODULE_MENU || !rac5_mode(&mode) || rac5_film_open()) {
        return 0;
    }

    /* The place of each mode. */
    switch (mode) {
        case RAC5_MODE_MENU:
            *context = "front_end";
            break;
        case RAC5_MODE_PLAY:
        case RAC5_MODE_SCENE:
            *context = play_context(module);
            break;
        case RAC5_MODE_UPGRADE:
            *context = "menu";
            break;
        case RAC5_MODE_PAUSE:
            *context = menu_context(module);
            break;
        /* A level that begins or ends. */
        default:
            break;
    }

    return 0;
}

int rac5_quick_select(int32_t slots[RAC5_QUICK_SELECT_SLOTS], int32_t* held) {
    uint32_t mode = RAC5_MODE_STARTING;

    /* Only in play is there a hand to put an item in, and two players have no Quick Select. */
    if (!rac5_mode(&mode) || mode != RAC5_MODE_PLAY || rac5_level_for_two()) {
        return 0;
    }

    /* Each slot's item, 0 for none. */
    for (uint32_t i = 0; i < RAC5_QUICK_SELECT_SLOTS; ++i) {
        slots[i] = GREF(int32_t, QUICK_SELECT + 4u * i);
    }

    *held = GREF(int32_t, HERO + HERO_ITEM);

    return 1;
}

int rac5_equip(int32_t item) {
    /* The hero may not change his weapon now, or he has not got that one: the Quick Select's own
     * two questions (seen in game code: LEVEL_01 0x0CA330, 0x024EC8). */
    if (func_L01_00D75790() == 0 || func_L01_00D70248(item, -1) == 0) {
        return 0;
    }

    func_L01_00D6EF10(HERO, item);

    return 1;
}

void rac5_touch_install(void) {
    openrac_game_touch = touch;
}
