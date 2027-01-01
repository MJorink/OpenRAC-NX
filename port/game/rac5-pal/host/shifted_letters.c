/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The letters of PAL's small texts. A letter with an accent, or of another alphabet, is taller than
 * the ones that the USA release has; where a text is made smaller, PAL draws such a letter half a
 * pixel higher or lower, through a rectangle of its own that takes the shift from a variable (seen
 * in game code: LEVEL_01 0x0A4760, and FRONTEND 0x00D298 and the two like it, which draw the text).
 * The buttons in such a text come the same way. The other rectangles are ../../rac5-ntsc/host/library_modules.c's. */
#include "draw.h"
#include "game_protos.h"
#include "key_caps.h"
#include "library.h"

/* How much lower the next rectangle is, in pixels. */
#define SHIFT RAC5_LEVEL_DATA_AT(0x001F7D28u)

/* The originals (libraries.tsv). */
void func_L01_00DEE6E0__game(
    short x,
    short y,
    short width,
    short height,
    float s0,
    float t0,
    float s1,
    float t1,
    unsigned int colour,
    unsigned int depth
);

void func_L01_00DF7BC0__game(
    unsigned int picture,
    short left,
    short top,
    short right,
    short bottom,
    unsigned short u0,
    unsigned short v0,
    unsigned short u1,
    unsigned short v1,
    unsigned int colour
);

/* rac5DrawShiftedRect, LEVEL_01 + 0x0A4760. */
void func_L01_00DEE6E0(
    short x,
    short y,
    short width,
    short height,
    float s0,
    float t0,
    float s1,
    float t1,
    unsigned int colour,
    unsigned int depth
) {
    if (rac5_draw_native()) {
        const float texels[4] = {s0, t0, s1, t1};
        const float top = (float)y + GREF(float, SHIFT);

        /* It is for one rectangle. */
        GREF(float, SHIFT) = 0.0f;
        rac5_draw_module_rect(x, top, width, height, texels, colour, depth);

        return;
    }

    func_L01_00DEE6E0__game(x, y, width, height, s0, t0, s1, t1, colour, depth);
}

/* rac5DrawShiftedLetter, LEVEL_01 + 0x0ADC40: draws the part u0, v0, u1, v1 of the font's picture. */
void func_L01_00DF7BC0(
    unsigned int picture,
    short left,
    short top,
    short right,
    short bottom,
    unsigned short u0,
    unsigned short v0,
    unsigned short u1,
    unsigned short v1,
    unsigned int colour
) {
    const float at[4] = {(float)left, (float)top, (float)right, (float)bottom};

    /* A button of the font that has a key now is that key. */
    if (!rac5_draw_key(picture, at, u0, v0, colour)) {
        func_L01_00DF7BC0__game(picture, left, top, right, bottom, u0, v0, u1, v1, colour);
    }
}
