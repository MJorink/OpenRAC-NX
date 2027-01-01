/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the on-screen pad's context and hints (game_host.h, openrac_game_touch), read from
 * the game's memory once a frame, as Up Your Arsenal's (rac3-pal/host/touch.c). It only reads. The
 * keyboard and mouse goes by the same contexts (game/rac4/keyboard_mouse).
 *
 * A level, alone, for two or in a match, by the mode its loop runs (rac4_game.h): play by the
 * hero's state and vehicle, including quick select. The pause menu uses "menu", other overlays,
 * upgrades and moby screens use "dialog", and movies, scenes, loads and waiting use "cutscene".
 * Outside a level a movie is "cutscene" as well, the title's "Press the START button" among them:
 * only Start leaves one. Everything else there is "front_end".
 *
 * The buttons are Up Your Arsenal's: a camera setting other than third person moves R1's and L1's
 * jobs to R2 and L2 (func_004908D0), and R1 then fires as Circle does (func_0053B578). */
#include <stdint.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

int rac4_touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]);

/* Returns whether hero state `state` is one of the swimming states (func_005274A0). */
static int swimming(int state) {
    return state >= 0x32 && state <= 0x36;
}

/* Returns whether hero state `state` is one of the grinding states (func_005274A0). */
static int grinding(int state) {
    return (state >= 0x27 && state <= 0x2A) || state == 0x3E || state == 0x3F;
}

/* Returns the context of the vehicle at `vehicle` for the hero at `hero`. */
static const char* vehicle_context(gaddr vehicle, gaddr hero) {
    /* The other seat only fires. */
    if (GREF(gaddr, vehicle + VEHICLE_DRIVER) != hero) {
        return "gunner";
    }

    const gaddr moby = GREF(gaddr, vehicle + VEHICLE_MOBY);

    /* The hoverbike jumps; the others have one set. */
    return moby != 0 && GREF(int16_t, moby + MOBY_OCLASS) == CLASS_HOVERBIKE ? "hoverbike"
                                                                             : "vehicle";
}

/* Returns the context in play. */
static const char* play_context(void) {
    const gaddr hero = rac4_hero();

    /* The level has not made him yet. */
    if (hero == 0) {
        return "cutscene";
    }

    const int state = GREF(int32_t, hero + HERO_STATE);
    const gaddr vehicle = GREF(gaddr, hero + HERO_VEHICLE);

    /* A vehicle has its own buttons. */
    if (state == STATE_VEHICLE && vehicle != 0) {
        return vehicle_context(vehicle, hero);
    }

    /* Swimming has its own buttons. */
    if (swimming(state)) {
        return "swim";
    }

    /* Grinding has its own buttons. */
    if (grinding(state)) {
        return "grind";
    }

    /* A hero with no health is dying: no strafe, so a toggle lets go. */
    if (GREF(float, hero + HERO_HEALTH) <= 0.0f) {
        return "default";
    }

    const unsigned player = GREF(uint32_t, hero + HERO_PLAYER);

    /* Lock-strafe and first person move R1's and L1's jobs. */
    return player < 10 && GREF(uint8_t, CAMERA_SETTINGS + player) != 0 ? "foot_strafe" : "foot";
}

/* Checks whether the first player's ring froze play (seen in game code: func_004A6AD8). */
static int quick_select_open(void) {
    const gaddr panel = 0x00308108u;
    const int freeze = 13;

    /* The mission results also use this overlay (seen in game code: func_L01_003CB160). */
    if (RAC4_HERE(int32_t, OVERLAY_KIND) != freeze) {
        return 0;
    }

    const int state = RAC4_HERE(int32_t, panel);

    /* State 4 opens, 5 waits, 6 and 7 turn the page, and 8 closes. */
    return state >= 4 && state <= 8;
}

/* Returns the on-screen pad context and clears the hint list. */
int rac4_touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]) {
    hints[0] = NULL;

    /* Outside a level the pad shows the menus, or how to leave a movie. */
    if (!rac4_in_level()) {
        *context = rac4_movie_plays() ? "cutscene" : "front_end";
        return 0;
    }

    /* The mode picks the context; any not listed is a movie, a scene or a wait. */
    switch (GREF(int32_t, GAME_MODE)) {
        case MODE_PLAY:
            *context = play_context();
            break;
        case MODE_PAUSE:
            *context = "menu";
            break;
        case MODE_OVERLAY:
            /* Dialogs have no binding for the ring's page button, Square or R1. */
            *context = quick_select_open() ? play_context() : "dialog";
            break;
        case MODE_MOBY:
        case MODE_UPGRADE:
            *context = "dialog";
            break;
        default:
            *context = "cutscene";
            break;
    }

    return 0;
}
