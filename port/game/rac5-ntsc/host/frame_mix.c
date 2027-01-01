/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Size Matters makes of the whole picture. When the game shows a frame it says how much of it
 * is seen (SYSTEM_SwapFrame); the rest is what was on the screen before, so that everything that
 * moves in a flight leaves a trail. A swirl (RENDEREFFECT_SwirlyEdgeBlur) draws the last picture
 * again in waves around the edges, and RENDEREFFECT_Color multiplies the picture by a colour. */
#include <string.h>

#include "draw.h"
#include "game_protos.h"
#include "openrac/frame.h"

/* The originals (libraries.tsv). */
void game_RENDEREFFECT_Color__FUi__game(unsigned int colour);
void game_DrawReferencedStripData__FUiP13WAVY_VERT_PS2__game(unsigned int count, gaddr vertices);
void game_SYSTEM_SwapFrame__FP10GSSettingsiiibUi__game(
    gaddr settings, int frame, int interlaced, int field, int wait, unsigned int colour
);

/* The port picture that has the last frame. The next one is the frame that is kept for it
 * (openrac_frame_previous). */
#define LAST_FRAME 0x4D495830u

/* The picture that is on the screen (gRT_FrontBuffer): its width and its height. The game
 * stretches its frame to it. */
#define SHOWN_WIDTH 0x01EF69E8u
#define SHOWN_HEIGHT 0x01EF69EAu

/* How much of the frame is seen, 0x80 for all of it: half the alpha of the colour, whose last step
 * the console rounds up. */
static unsigned int s_seen = 0x80;

/* The frames that were kept without a pause have one number. */
static unsigned int s_run;

/* Whether this frame belongs to such a run. */
static int s_running;

/* Whether the frame drawn now shows the last one. */
static int s_wanted;

/* SYSTEM_SwapFrame: shows the frame. */
void game_SYSTEM_SwapFrame__FP10GSSettingsiiibUi(
    gaddr settings, int frame, int interlaced, int field, int wait, unsigned int colour
) {
    s_seen = colour >> 25;

    if (s_seen == 0x7F) {
        s_seen = 0x80;
    }

    game_SYSTEM_SwapFrame__FP10GSSettingsiiibUi__game(
        settings, frame, interlaced, field, wait, colour
    );
}

/* The number of this frame's run, a new one after a frame that was not kept. */
static unsigned int current_run(void) {
    if (!s_running) {
        ++s_run;
        s_running = 1;
    }

    return s_run;
}

void rac5_mix_frame(void) {
    const int wanted = s_wanted;

    s_wanted = 0;

    if (s_seen == 0x80 && !wanted) {
        s_running = 0;
        return;
    }

    openrac_frame_previous(LAST_FRAME, current_run());

    if (s_seen != 0x80) {
        openrac_frame_picture(
            LAST_FRAME,
            NULL,
            (0x80 - s_seen) << 24 | 0x808080u,
            OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE
        );
    }

    /* Kept without holes: the picture is mixed by its own alpha too. The window's 1.0 is the
     * chip's 0xFF there, twice its full alpha, so this is the half. */
    (void)openrac_frame_fill_depth(
        NULL,
        0x40000000u,
        OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE,
        0,
        24,
        OPENRAC_DEPTH_ALWAYS,
        OPENRAC_WRITE_ALPHA
    );
    openrac_frame_snapshot(LAST_FRAME + 1);
}

/* DrawReferencedStripData: a column of the swirl, `count` vertices of the last frame in 2D pixels.
 * */
void game_DrawReferencedStripData__FUiP13WAVY_VERT_PS2(unsigned int count, gaddr vertices) {
    enum {
        MOST = 64,
        /* A vertex: the place in the picture in its pixels, the colour, the place. */
        VERTEX_BYTES = 0x30,
        COLOUR = 0x10,
        PLACE = 0x20,
        WAVES = 11 /* the game's vertex program */
    };

    if (!rac5_draw_native() || count > MOST) {
        game_DrawReferencedStripData__FUiP13WAVY_VERT_PS2__game(count, vertices);
        return;
    }

    rac5_particle_vertex strip[MOST];

    game_SYSTEM_ActivateMicrocode__F13PS2_MICROCODE(WAVES);

    /* Before the first of them. */
    if (!s_wanted) {
        s_wanted = 1;
        rac5_draw_previous(LAST_FRAME, current_run());
    }

    const float width = GREF(uint16_t, SHOWN_WIDTH);
    const float height = GREF(uint16_t, SHOWN_HEIGHT);
    /* The game shows its frame half a pixel further to the right and down than it drew it. */
    const float shift = 0.5f;

    memset(strip, 0, sizeof(strip));

    for (unsigned int i = 0; i < count; ++i) {
        const gaddr from = vertices + i * VERTEX_BYTES;

        strip[i].uv[0] = (GREF(float, from) - shift) / width;
        strip[i].uv[1] = (GREF(float, from + 4) - shift) / height;
        memcpy(strip[i].colour, G(from + COLOUR), sizeof(strip[i].colour));
        memcpy(strip[i].position, G(from + PLACE), sizeof(strip[i].position));
    }

    rac5_draw_picture_strip(strip, (int)count, LAST_FRAME);
}

/* RENDEREFFECT_Color: takes away what `colour` lacks of white, after the picture was darkened by
 * its alpha. */
void game_RENDEREFFECT_Color__FUi(unsigned int colour) {
    if (!rac5_draw_native()) {
        game_RENDEREFFECT_Color__FUi__game(colour);
        return;
    }

    const unsigned int kept = (0xFFu - (colour >> 24)) >> 1;

    /* The darkest alpha is the full one but for a step, which the console rounds off. */
    if (kept < 0x7F) {
        rac5_draw_fill((0x80u - kept) << 24, OPENRAC_BLEND_MULTIPLY);
    }

    rac5_draw_fill((kept + 1) << 24 | (~colour & 0xFFFFFFu), OPENRAC_BLEND_SUBTRACT);
}
