/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * From Size Matters' world onto the chip's picture and back. Some of the game's effects (fire,
 * smoke, shots) project their corners themselves and hand over pixels with a depth. Back in the
 * world they are drawn with everything else there: hidden by what is before them, and sharp in a
 * larger window. */
#include <math.h>
#include <string.h>

#include "draw.h"
#include "game_protos.h"

/* The game's matrix stack from the camera's cube onto the chip's picture, for what is in the
 * world. */
#define SCREEN_STACK 4

/* `out` = `a` times `b`, in columns. */
static void multiply(double out[4][4], float a[4][4], double b[4][4]) {
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            out[c][r] = (double)a[0][r] * b[c][0] + (double)a[1][r] * b[c][1]
                        + (double)a[2][r] * b[c][2] + (double)a[3][r] * b[c][3];
        }
    }
}

/* The row at or below `column` with the largest number in that column. */
static int pivot_of(double m[4][8], int column) {
    int best = column;

    for (int r = column + 1; r < 4; ++r) {
        best = fabs(m[r][column]) > fabs(m[best][column]) ? r : best;
    }

    return best;
}

/* `out` = the inverse of `in`, by elimination. 0 when it has none. */
static int invert(double out[4][4], double in[4][4]) {
    double m[4][8] = {{0.0}};

    /* The matrix by rows, and the unit matrix beside it. */
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            m[r][c] = in[c][r];
        }

        m[r][4 + r] = 1.0;
    }

    for (int column = 0; column < 4; ++column) {
        const int pivot = pivot_of(m, column);
        double row[8];

        if (m[pivot][column] == 0.0) {
            return 0;
        }

        memcpy(row, m[pivot], sizeof(row));
        memcpy(m[pivot], m[column], sizeof(row));

        for (int c = 0; c < 8; ++c) {
            m[column][c] = row[c] / row[column];
        }

        /* Out of every other row. */
        for (int r = 0; r < 4; ++r) {
            const double part = r == column ? 0.0 : m[r][column];

            for (int c = 0; c < 8; ++c) {
                m[r][c] -= part * m[column][c];
            }
        }
    }

    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out[c][r] = m[r][4 + c];
        }
    }

    return 1;
}

int rac5_take_projection(rac5_projection* out) {
    const gaddr screen =
        (gaddr)game_GetMatrix__Q34scee3Psp3GumQ44scee3Psp2Gu11EMatrixType(SCREEN_STACK);
    double seen[4][4];
    double cube[4][4];

    if (screen == 0) {
        return 0;
    }

    rac5_copy_rows(out->screen, screen, 4);

    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 4; ++r) {
            seen[c][r] = rac5_draw.view[c][r];
        }
    }

    multiply(cube, rac5_draw.projection, seen);
    multiply(out->forth, out->screen, cube);

    return invert(out->back, out->forth);
}

int rac5_project(const rac5_projection* projection, const float world[3], float chip[3]) {
    double at[4];

    for (int r = 0; r < 4; ++r) {
        at[r] = projection->forth[0][r] * world[0] + projection->forth[1][r] * world[1]
                + projection->forth[2][r] * world[2] + projection->forth[3][r];
    }

    if (at[3] <= 0.0) {
        return 0;
    }

    for (int r = 0; r < 3; ++r) {
        chip[r] = (float)(at[r] / at[3]);
    }

    return 1;
}

int rac5_unproject(const rac5_projection* projection, const float chip[3], float world[3]) {
    /* The camera's cube ends at one unit from its middle: the nearest and the farthest depth. */
    const float middle = projection->screen[3][2];
    const float half = fabsf(projection->screen[2][2]);
    double at[4];

    if (chip[2] < middle - half || chip[2] > middle + half) {
        return 0;
    }

    for (int r = 0; r < 4; ++r) {
        at[r] = projection->back[0][r] * chip[0] + projection->back[1][r] * chip[1]
                + projection->back[2][r] * chip[2] + projection->back[3][r];
    }

    if (at[3] <= 0.0) {
        return 0;
    }

    for (int r = 0; r < 3; ++r) {
        world[r] = (float)(at[r] / at[3]);
    }

    return 1;
}
