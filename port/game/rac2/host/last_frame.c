/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: the Insomniac Museum's "Screen buffer effects" exhibit (level 30, class 2948, drawn
 * by func_L30_003D9E60). It is a see-through panel that faces the camera and has the buffer the
 * console is showing as its texture: the last finished frame with its HUD, in which the panel is
 * seen again, and so on. RenderFrame (func_0027BD70) copies the world to the shown buffer and draws
 * the HUD over it there, whose last step but the fades is a DoGifPaging: after each one the window
 * keeps the picture as a port picture, the last one staying, and the panel samples that in the next
 * frame. Only a frame that draws such a quad is kept.
 */
#include "last_frame.h"

#include "game/common/lib/effect_texture.h"
#include "openrac/frame.h"
#include "rac2.h"

/* The last finished frame (a port picture id). */
#define LAST_FRAME 0x52320020u

/* The rows of the exhibit's texture, and those the shown buffer fills: nothing is drawn below. */
#define TEXTURE_ROWS 512.0f
#define SHOWN_ROWS ((float)RAC2_K(SHOWN_ROWS, 448, func_0027B440))

/* Whether a quad of this frame sampled the last one, whether this one is kept, and whether the last
 * one was. */
static int s_wanted, s_keeping, s_kept;

/* Cuts the side of `q` between corners `a` and `b` at the last row of the picture (t of 1). The rows
 * past it are black, which adds nothing. */
static void cut_side(openrac_game_quad* q, int a, int b) {
    const int below = q->st[a][1] > q->st[b][1] ? a : b;
    const int above = below == a ? b : a;
    const float high = q->st[above][1], low = q->st[below][1];

    /* All of it is in the picture, or none. */
    if (low <= 1.0f || high >= 1.0f) {
        return;
    }

    const float part = (1.0f - high) / (low - high);

    /* The lower corner's four components. */
    for (int i = 0; i < 4; ++i) {
        const float from = q->corner[above][i];

        q->corner[below][i] = from + (q->corner[below][i] - from) * part;
    }

    q->st[below][0] = q->st[above][0] + (q->st[below][0] - q->st[above][0]) * part;
    q->st[below][1] = 1.0f;
}

int rac2_last_frame_quad(openrac_world_quad* quad) {
    openrac_game_quad* q = &quad->quad;

    /* Another texture. */
    if (!openrac_effect_last_frame(quad->settings.texture)) {
        return 0;
    }

    s_wanted = 1;

    /* The frame before was not kept: the panel shows from the next one on. */
    if (!s_kept) {
        return 1;
    }

    /* From parts of the texture to parts of the picture. */
    for (int k = 0; k < 4; ++k) {
        q->st[k][1] *= TEXTURE_ROWS / SHOWN_ROWS;
    }

    cut_side(q, 0, 1);
    cut_side(q, 2, 3);
    q->picture = LAST_FRAME;
    openrac_world_quad_draw(quad, OPENRAC_STRIP_KEPT);

    return 1;
}

void rac2_last_frame_begin(void) {
    s_kept = s_keeping;
    s_keeping = 0;
    s_wanted = 0;
}

void rac2_last_frame_drawn(void) {
    /* A quad of this frame showed the last one: the next frame's will show this one. */
    if (s_wanted) {
        rac2_anchor();
        openrac_frame_snapshot(LAST_FRAME);
        s_keeping = 1;
    }
}
