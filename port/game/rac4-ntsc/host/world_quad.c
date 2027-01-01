/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the quads its effects draw in the world (libraries.tsv), those that show the frame
 * behind them too (heat, lenses, screens). One routine draws them all with the record the other
 * games have (common/lib/world_quad.h); it still runs, so what it sets for the drawing after it
 * is followed (draw_state.c), and its list is not sent.
 */
#include "../../common/lib/world_quad.h"

#include <math.h>
#include <string.h>

#include "draw_state.h"
#include "render.h"
#include "textures.h"

/* What the game knows to be set already, so as not to set it twice; its first byte: in use. */
#define KNOWN_SETTINGS 0x00239540u

void func_0044DB58__game(gaddr list, gaddr record, gaddr matrix, int flags);
void func_0044DAB0__game(gaddr arrays, int flags);
void func_L01_0054FF10__game(gaddr arrays, gaddr matrix, int flags);
int func_0044DF08(int list, unsigned int name, long long word);
void func_004E7990(int name, unsigned long long word, int unused);

/* Gives a draw callback's quad its owner, the callback's argument, and an id that is the same from
 * one tick to the next while the callback draws the same quads, so that a frame between ticks moves
 * it from the last tick's corners (rac3-pal/host/render.c, rac3_world_quad). */
static void name_quad(openrac_game_quad* quad) {
    /* Outside the callbacks nothing says whose it is. */
    if (rac4_draw_owner == 0) {
        return;
    }

    const uint32_t words[3] = {rac4_draw_callback, rac4_draw_owner, rac4_draw_ordinal++};
    uint32_t h = 2166136261u;

    /* The callback, its argument and the quad's place in what it draws. */
    for (int i = 0; i < 3; ++i) {
        h = (h ^ words[i]) * 16777619u;
    }

    quad->id = 0x40000000u | (h & 0x3FFFFFFFu);
    quad->owner = quad->parent = rac4_draw_owner;
}

int rac4_quads_wide;

/* The camera: where it is, and its axes forward and left (0x004EC3F0). */
#define CAMERA_PLACE 0x00229BC0u
#define CAMERA_FORWARD 0x00229BE0u
#define CAMERA_LEFT 0x00229BF0u

static float dot(const float* a, const float* b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* A flat quad that stands square before the camera and reaches a little past a 4:3 picture's sides
 * (the weapon upgrade's, 7 to each side 10 away, 0x004EC3F0) reaches past the wider picture's. The
 * noise and the lines over it reach far enough as they are, and keep their size. */
static void widen_backdrop(openrac_game_quad* quad) {
    const float* const eye = (const float*)G(OPENRAC_DATA(CAMERA_PLACE));
    const float* const forward = (const float*)G(OPENRAC_DATA(CAMERA_FORWARD));
    const float* const left = (const float*)G(OPENRAC_DATA(CAMERA_LEFT));
    const float wider = openrac_game_picture_wider();
    float away[4], side[4];

    for (int i = 0; i < 4; ++i) {
        const float from[3] =
            {quad->corner[i][0] - eye[0], quad->corner[i][1] - eye[1], quad->corner[i][2] - eye[2]};

        away[i] = dot(from, forward);
        side[i] = dot(from, left);
    }

    for (int i = 0; i < 4; ++i) {
        const float half = fabsf(side[i]);

        /* Square to the view, as far to the left as to the right, and near a 4:3 picture's width. */
        if (away[i] <= 0.0f || fabsf(away[i] - away[0]) > 0.01f * away[0]
            || fabsf(half - fabsf(side[0])) > 0.01f * away[0] || half < 0.6f * away[i]
            || half > 0.8f * away[i]) {
            return;
        }
    }

    for (int i = 0; i < 4; ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            quad->corner[i][axis] += left[axis] * side[i] * (wider - 1.0f);
        }
    }
}

/* 0x0044DB58: the world's quad: its record, and a matrix for its corners or 0. */
void func_0044DB58(gaddr list, gaddr record, gaddr matrix, int flags) {
    openrac_world_quad quad;
    float width, height;

    rac4_in_world_quad++;
    func_0044DB58__game(list, record, matrix, flags);
    rac4_in_world_quad--;
    openrac_world_quad_read(&quad, record, matrix);

    if (rac4_quads_wide) {
        widen_backdrop(&quad.quad);
    }

    name_quad(&quad.quad);

    /* The routine takes one of its prepared blends for the record's (0x003D7770), with its own
     * weight: what is set after it is what the quad is drawn with. */
    const uint64_t texture = quad.settings.texture, filter = quad.settings.filter;

    quad.settings = openrac_strip_state_now();
    quad.settings.texture = texture;
    quad.settings.filter = filter;
    quad.fogged = 1;

    /* The frame's own buffers are 512 texels a side, of which the screen is a part. */
    if (rac4_texture_frame(texture, &width, &height)) {
        const float across = (float)(1u << ((texture >> 26) & 0xFu)) / width;
        const float down = (float)(1u << ((texture >> 30) & 0xFu)) / height;

        for (int i = 0; i < 4; ++i) {
            quad.quad.st[i][0] *= across;
            quad.quad.st[i][1] *= down;
        }
    }

    openrac_world_quad_draw(&quad, rac4_strip_image(texture, &quad.quad.image));
}

/* The blends of the lines over a monitor, and of the two draws that make them. */
enum {
    BLEND_LINES = 0x41, /* (Cd - Cs) As + Cd: the window weighs Cd by no more than 1 in one draw */
    BLEND_LIFT = 0x49,  /* Cd As + Cd */
    BLEND_TAKE = 0x42   /* Cd - Cs As */
};

int rac4_corner_quad(gaddr positions, gaddr colours, gaddr coordinates) {
    openrac_world_quad quad;
    int found = OPENRAC_STRIP_NO_IMAGE;

    memset(&quad, 0, sizeof quad);
    quad.settings = openrac_strip_state_now();
    quad.fogged = 1;

    const int lines = quad.settings.blend == BLEND_LINES;

    /* The mask of a patch of heat haze (jump pads, jets) stays a strip, as the copy of the frame
     * that is laid over it: the window makes one patch of the two (renderer::frame_copy_haze). As a
     * quad it would come after the copy, which would then show as a square. */
    if (rac4_texture_haze_mask(quad.settings.texture)) {
        return 0;
    }

    /* Not a panel: a picture of the game's. */
    if (!rac4_texture_panel(quad.settings.texture)) {
        found = rac4_strip_image(quad.settings.texture, &quad.quad.image);

        if (found != OPENRAC_STRIP_IMAGE) {
            return 0;
        }
    }

    memcpy(quad.quad.corner, G(positions), sizeof quad.quad.corner);
    memcpy(quad.quad.rgba, G(colours), sizeof quad.quad.rgba);
    memcpy(quad.quad.st, G(coordinates), sizeof quad.quad.st);

    if (rac4_quads_wide) {
        widen_backdrop(&quad.quad);
    }

    name_quad(&quad.quad);

    /* The lines over a monitor: Cd is lifted first, then their picture taken from it. */
    if (lines && found == OPENRAC_STRIP_IMAGE) {
        quad.settings.blend = BLEND_LIFT;
        openrac_world_quad_draw(&quad, found);
        quad.settings.blend = BLEND_TAKE;
    }

    openrac_world_quad_draw(&quad, found);

    return 1;
}

/* 0x0044DAB0: the world's quad without a matrix, its corners, colours and coordinates in `arrays`. */
void func_0044DAB0(gaddr arrays, int flags) {
    rac4_in_corner_quad++;
    func_0044DAB0__game(arrays, flags);
    rac4_in_corner_quad--;
}

/* L01 0x0054FF10: the same, its corners moved by `matrix` first. */
void func_L01_0054FF10(gaddr arrays, gaddr matrix, int flags) {
    rac4_in_corner_quad++;
    func_L01_0054FF10__game(arrays, matrix, flags);
    rac4_in_corner_quad--;
}

/* 0x0044DE80: one setting, left out when it is known to be set and need not be repeated. The
 * decompiled C takes the word as 32 bits, which loses a blend's weight. */
void func_0044DE80(int list, int name, unsigned long long word, int always) {
    if (RAC4_WORD(uint8_t, KNOWN_SETTINGS) == 0) {
        func_004E7990(name, word, 0);
    } else if (func_0044DF08(list, (unsigned int)name, (long long)word) != 0 || always != 0) {
        func_004E7990(name, word, 1);
    }
}
