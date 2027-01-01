/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's letterbox (0x005B0A10 in level 0's program, the same in every level's), as Up Your
 * Arsenal's (rac3-pal/host/ui2d.c, letterbox_bars): while its word is set the bars' height climbs a
 * line a frame to 52, and goes down again after. The game's routine runs, which keeps the height;
 * its packet is not sent, and the bars are drawn through the shared 2D layer. The game leaves them
 * out with its own wide picture on, which the port keeps off (options.c).
 *
 * While cutscenes keep their 16:9 frame (docs/port/WIDE_SCENES.md) the window crops the bars' rows
 * instead, and only a picture narrower than 16:9 has bars, for what is past it.
 */
#include <math.h>
#include <string.h>

#include "draw_state.h"
#include "openrac/game_host.h"
#include "openrac/ui.h"

/* Level 0's globals: the word that asks for the bars, and their height. */
#define LETTERBOX_ON 0x002221B0u
#define LETTERBOX_HEIGHT 0x002221B4u
/* The bars' height once they are fully in. */
#define LETTERBOX_ROWS 52.0f

/* The bars leave 16:9 of a 4:3 screen: how much of the height they cover, both together. */
#define LETTERBOX_PART 0.25f

void func_L00_005B0A10__game(void);

/* The part of the height that is past 16:9, both sides together; 3/4 is 4:3 over 16:9. */
static float past_wide(void) {
    return fmaxf(1.0f - openrac_game_picture_wider() * 0.75f, 0.0f);
}

float rac4_letterbox_open(void) {
    int width, height;

    if (!openrac_game_cutscenes_framed()) {
        return 0.0f;
    }

    rac4_screen_size(&width, &height);

    return (LETTERBOX_PART - past_wide()) * 0.5f * (float)height;
}

void func_L00_005B0A10(void) {
    func_L00_005B0A10__game();

    const int32_t on = GREF(int32_t, OPENRAC_LDATA(0, LETTERBOX_ON));
    const int32_t rows = GREF(int32_t, OPENRAC_LDATA(0, LETTERBOX_HEIGHT));
    const int framed = openrac_game_cutscenes_framed();
    float tall = (float)rows;
    int width, height;

    openrac_game_scene_crop(framed && on != 0);

    if (rows <= 0) {
        return;
    }

    rac4_ui_install();
    rac4_screen_size(&width, &height);

    /* The rows past 16:9, sliding as the game's do. */
    if (framed) {
        tall = past_wide() * 0.5f * (float)height * tall / LETTERBOX_ROWS;
    }

    /* A picture of 16:9 or wider needs none. */
    if (tall <= 0.0f) {
        return;
    }

    const float bars[2][4] = {
        {0.0f, 0.0f, (float)width, tall},
        {0.0f, (float)height - tall, (float)width, (float)height},
    };
    const uint32_t black[4] = {0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u};

    openrac_ui_draw_rect(NULL, bars[0], NULL, black, OPENRAC_UI_FLAT);
    openrac_ui_draw_rect(NULL, bars[1], NULL, black, OPENRAC_UI_FLAT);
}
