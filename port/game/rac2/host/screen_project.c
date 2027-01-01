/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: a world point put on the screen where the player's Field of View draws it.
 *
 * gfx_project_world_point_to_screen puts a world point on the screen with the game's own camera:
 * its x and y in sixteenths of a pixel around the screen's middle (2048), its depth beside them
 * (seen in game code: gfx_project_world_point_to_screen). The target ring over an enemy, the sun's
 * lens flare and the other marks drawn over the world take their place from it. The player's Field
 * of View zooms the drawn world's projection (frontend/scene_frame.cpp), not the game's: at 120%
 * the world is drawn smaller about the middle and the ring stayed where 100% would draw the enemy.
 * Divide the distance from the middle by the window's lens so the mark follows the world.
 * At 100% and without a window the lens is 1 and nothing moves.
 */
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The screen's middle, in the point's sixteenths of a pixel (2048 pixels). */
#define SCREEN_MIDDLE (2048.0f * 16.0f)

/* gfx_project_world_point_to_screen: puts the world point at `world` on the screen into `screen`
 * (x and y, then the depth). */
void func_00279BD8(gaddr screen, gaddr world) {
    func_00279BD8__game(screen, world);

    static const unsigned char* fix;

    /* The first call looks up the switch. */
    if (!fix) {
        fix = openrac_game_fix("fix_fov_marks");
    }

    const float lens = *fix ? openrac_game_view_lens() : 1.0f;

    /* The game's own view: its point stands. */
    if (lens == 1.0f || !(lens > 0.0f)) {
        return;
    }

    GREF(float, screen) = SCREEN_MIDDLE + (GREF(float, screen) - SCREEN_MIDDLE) / lens;
    GREF(float, screen + 4u) = SCREEN_MIDDLE + (GREF(float, screen + 4u) - SCREEN_MIDDLE) / lens;
}
