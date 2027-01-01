/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors */
#include "mp_steel.h"

#include <math.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/ui.h"

/* The layouts' file (IDENTIFIED.tsv, gui_layouts), and in it the shapes of the menus' frame, which
 * func_0049C988 places: a pointer to its points, one to its corners' numbers at +0xC, how many
 * there are of each at +0x10 and +0x12, and at +0x14 whether it is lines. */
#define GUI_LAYOUTS 0x00270CC0u
#define SHAPE_CORNERS 0xCu
#define SHAPE_POINT_COUNT 0x10u
#define SHAPE_PART_COUNT 0x12u
#define SHAPE_LINES 0x14u
#define SCREEN_WIDE 512.0f
/* How near a side counts as at it. */
#define SCREEN_EDGE 2.0f
#define SCREEN_HIGH 416.0f
/* A shape's points are in sixteenths of a pixel. */
#define POINT 16.0f

static const uint16_t SHAPES[OPENRAC_STEEL_SHAPES] = {
    0x154, 0x1B8, 0x21C, 0x280, 0x2F4, 0x368, 0x3DC, 0x444, 0x558, 0x5F4,
    0x658, 0x6BC, 0x720, 0x834, 0x8C4, 0x92C, 0x994, 0x9FC, 0xAA8,
};

static void point_of(gaddr points, unsigned number, float* x, float* y) {
    *x = (float)GREF(int16_t, points + 4u * number) / POINT;
    *y = (float)GREF(int16_t, points + 4u * number + 2u) / POINT;
}

int rac4_steel_shape(int number, openrac_front_shape* out) {
    if (number < 0 || number >= OPENRAC_STEEL_SHAPES) {
        return 0;
    }

    const gaddr shape = OPENRAC_DATA(GUI_LAYOUTS) + SHAPES[number];
    const gaddr points = GREF(gaddr, shape);
    const gaddr corners = GREF(gaddr, shape + SHAPE_CORNERS);
    const unsigned count = GREF(uint16_t, shape + SHAPE_POINT_COUNT);
    const unsigned parts = GREF(uint16_t, shape + SHAPE_PART_COUNT);
    const int lines = GREF(uint8_t, shape + SHAPE_LINES) != 0;

    if (points == 0 || points >= GUEST_RAM_SIZE - 0x400u || corners == 0
        || corners >= GUEST_RAM_SIZE - 0x100u || parts > OPENRAC_FRONT_QUADS
        || count > OPENRAC_FRONT_CORNERS || (lines && 4 * parts > OPENRAC_FRONT_CORNERS)) {
        return 0;
    }

    out->quads = (int)parts;
    out->textured = 0;

    if (!lines) {
        out->corners = (int)count;

        for (unsigned n = 0; n < count; n++) {
            point_of(points, n, &out->x[n], &out->y[n]);
        }
        for (unsigned n = 0; n < 4 * parts; n++) {
            const unsigned corner = GREF(uint8_t, corners + n);

            out->quad[n / 4][n % 4] = (uint8_t)(corner < count ? corner : 0);
        }
    } else {
        out->corners = (int)(4 * parts);

        for (unsigned n = 0; n < parts; n++) {
            float x[2], y[2];

            point_of(points, GREF(uint8_t, corners + 2 * n), &x[0], &y[0]);
            point_of(points, GREF(uint8_t, corners + 2 * n + 1), &x[1], &y[1]);

            const float dx = x[1] - x[0], dy = y[1] - y[0];
            const float length = fmaxf(sqrtf(dx * dx + dy * dy), 0.001f);

            for (unsigned k = 0; k < 4; k++) {
                const float side = (k & 1) != 0 ? -0.5f : 0.5f;

                out->x[4 * n + k] = x[k >> 1] - dy / length * side;
                out->y[4 * n + k] = y[k >> 1] + dx / length * side;
                out->quad[n][k] = (uint8_t)(4 * n + k);
            }
        }
    }

    for (int n = 0; n < out->corners; n++) {
        out->x[n] /= SCREEN_WIDE;
        out->y[n] /= SCREEN_HIGH;
    }

    return 1;
}

static float least(const float x[4]) {
    return fminf(fminf(x[0], x[1]), fminf(x[2], x[3]));
}

static float most(const float x[4]) {
    return fmaxf(fmaxf(x[0], x[1]), fmaxf(x[2], x[3]));
}

static void pen_part(
    const float* origin, const float x[4], const float y[4], const uint32_t rgba[4]
) {
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);

    for (int n = 0; n < 4; n++) {
        quad.x[n] = x[n] + (origin != NULL ? origin[0] : 0.0f);
        quad.y[n] = y[n] + (origin != NULL ? origin[1] : 0.0f);
    }

    memcpy(quad.rgba, rgba, sizeof quad.rgba);
    quad.flags = OPENRAC_UI_FLAT | OPENRAC_UI_SHADED;
    openrac_ui_draw_quad(&quad);
}

/* The colour halfway between two. */
static uint32_t between(uint32_t a, uint32_t b) {
    return (a & b) + ((a ^ b) >> 1 & 0x7F7F7F7Fu);
}

static void pen_quad(void* user, const float x[4], const float y[4], const uint32_t rgba[4]) {
    const float* origin = user;

    if (origin == NULL || least(x) + origin[0] > SCREEN_EDGE
        || most(x) + origin[0] < SCREEN_WIDE - SCREEN_EDGE) {
        pen_part(origin, x, y, rgba);
        return;
    }

    /* One as wide as the game's screen would be taken for a plate over the whole of a wider window: it
     * goes in quarters, their corners in rows of three. */
    float across[9], down[9];
    uint32_t ink[9];

    for (int n = 0; n < 4; n++) {
        const int at = 2 * (n & 1) + 6 * (n >> 1);

        across[at] = x[n];
        down[at] = y[n];
        ink[at] = rgba[n];
    }

    /* The middles of the four sides, then the middle of all. */
    static const int MIDDLES[5][3] = {{1, 0, 2}, {3, 0, 6}, {5, 2, 8}, {7, 6, 8}, {4, 3, 5}};

    for (int n = 0; n < 5; n++) {
        const int at = MIDDLES[n][0], one = MIDDLES[n][1], other = MIDDLES[n][2];

        across[at] = (across[one] + across[other]) / 2;
        down[at] = (down[one] + down[other]) / 2;
        ink[at] = between(ink[one], ink[other]);
    }

    for (int n = 0; n < 4; n++) {
        const int at = (n & 1) + 3 * (n >> 1);

        pen_part(
            origin,
            (const float[4]){across[at], across[at + 1], across[at + 3], across[at + 4]},
            (const float[4]){down[at], down[at + 1], down[at + 3], down[at + 4]},
            (const uint32_t[4]){ink[at], ink[at + 1], ink[at + 3], ink[at + 4]}
        );
    }
}

static void pen_shape(void* user, int number, float x, float y, uint32_t rgba) {
    static openrac_front_shape shape;
    const uint32_t colours[4] = {rgba, rgba, rgba, rgba};

    if (!rac4_steel_shape(number, &shape)) {
        return;
    }

    for (int n = 0; n < shape.quads; n++) {
        float at_x[4], at_y[4];

        for (int k = 0; k < 4; k++) {
            at_x[k] = x + shape.x[shape.quad[n][k]] * SCREEN_WIDE;
            at_y[k] = y + shape.y[shape.quad[n][k]] * SCREEN_HIGH;
        }

        pen_quad(user, at_x, at_y, colours);
    }
}

openrac_steel_pen rac4_steel_pen_at(const float origin[2], float size) {
    return (openrac_steel_pen){(void*)origin, pen_quad, pen_shape, size, size};
}

const openrac_steel_pen rac4_steel_pen = {NULL, pen_quad, pen_shape, 1.0f, 1.0f};
