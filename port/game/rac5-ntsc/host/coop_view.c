/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_view.h. The game's two views are each as wide as the screen and half as high, with the
 * same angle from top to bottom as a view of the whole screen. So the world needs no more than the
 * window's own camera, and the HUD keeps its size: what a part of it has in the upper half of the
 * view stays at the top of the picture, and the rest goes down to the bottom. */
#include "coop_view.h"

#include "coop.h"
#include "draw.h"
#include "openrac/game_host.h"

/* The levels for two players. The menu before them has one view. */
#define LEVEL_FIRST 16
#define LEVEL_LAST 19

/* The height of a view, of two on the screen. */
#define VIEW_HEIGHT (RAC5_SCREEN_HEIGHT / 2.0f)

/* What a part is for when it is for both players. */
#define WHOLE_SCREEN 2

/* The part of the HUD that is drawn now: its view, whether an item of it was seen, and how far
 * down it goes. */
static struct {
    int place;
    int begun;
    float down;
} s_part = {WHOLE_SCREEN, 0, 0.0f};

int rac5_coop_view_player(void) {
    const int level = openrac_game_loaded_overlay();

    return rac5_coop_on() && level >= LEVEL_FIRST && level <= LEVEL_LAST ? rac5_coop_own() : -1;
}

void rac5_coop_view_part(int place) {
    s_part.place = place;
    s_part.begun = 0;
}

int rac5_coop_view_item(openrac_game_ui_item* item) {
    const int player = rac5_coop_view_player();

    /* Both views, or something over both of them. */
    if (player < 0 || s_part.place >= WHOLE_SCREEN) {
        return 1;
    }

    /* The other player's HUD. */
    if (s_part.place != player) {
        return 0;
    }

    /* The first item says where the part is: it stays together, a gauge with its frame. */
    if (!s_part.begun) {
        const float middle = 0.25f * (item->y[0] + item->y[1] + item->y[2] + item->y[3]);
        const float in_view = middle - (float)player * VIEW_HEIGHT;

        s_part.begun = 1;
        s_part.down = in_view > VIEW_HEIGHT / 2.0f ? VIEW_HEIGHT : 0.0f;
        s_part.down -= (float)player * VIEW_HEIGHT;
    }

    /* Each corner. */
    for (int i = 0; i < 4; i++) {
        item->y[i] += s_part.down;
    }

    /* What it is cut to goes with it: a message is cut to its box. */
    if (item->flags & OPENRAC_UI_CLIP) {
        item->clip[1] += s_part.down;
        item->clip[3] += s_part.down;
    }

    return 1;
}
