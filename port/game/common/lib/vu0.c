/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The vector library's rotations (libvu0), which the game calls and which
 * are assembly in the decompilation: m0 = the rotation by angle about one
 * axis, applied to m1. A matrix is four rows of four floats, a vector is
 * multiplied on the left (v' = v m), as the game's own matrix code does.
 *
 * Written from the library's instructions, which are the same in Ratchet &
 * Clank and Up Your Arsenal: every step in their order, in the console's
 * arithmetic (vu_ops.h). */
#include <string.h>

#include "game/common/lib/vu_ops.h"
#include "openrac/game_host.h"
#include "openrac/game_lib.h"

/* The library's pi/2 (0x3FC90FDB) and the coefficients of its sine: x^9, x^7, x^5 and x^3
 * (0x362E9C14, 0xB94FB21F, 0x3C08873E, 0xBE2AAAA4). */
static const float kHalfPi = 0x1.921fb6p+0f;
static const float kSeries[4] =
    {0x1.5d3828p-19f, -0x1.9f643ep-13f, 0x1.110e7cp-7f, -0x1.555548p-3f};

/* The library's _vu0ECOSSIN: the cosine of `angle` as the sine of pi/2 less its size, summed from
 * the x^3 term up, and the sine as the root of 1 - cosine^2, with the angle's sign. */
static void cosine_sine(float angle, float* cosine, float* sine) {
    const int negative = openrac_ps2_lt(angle, 0.0f);

    const float x = negative ? vu_add(kHalfPi, angle) : vu_sub(kHalfPi, angle);
    const float x2 = vu_mul(x, x);
    float sum = vu_add(0.0f, x);

    /* One term at a time: the coefficient times x, then times x^2 as often as the term has it. */
    for (int term = 3; term >= 0; --term) {
        float value = vu_mul(kSeries[term], x);

        /* The x^3 term takes x^2 once, the x^9 term four times. */
        for (int power = 0; power < 4 - term; ++power) {
            value = vu_mul(value, x2);
        }

        sum = vu_add(sum, value);
    }

    const float root = openrac_ps2_sqrt(vu_sub(1.0f, vu_mul(sum, sum)));

    *cosine = sum;
    *sine = negative ? vu_sub(0.0f, root) : root;
}

/* Writes to `out` the matrix at `in` times the rotation by `angle` radians about `axis` (0 x, 1 y,
 * 2 z). `out` may be `in`: the product is built in a local first. */
static void rotate(gaddr out, gaddr in, int axis, float angle) {
    float c, s;
    cosine_sine(angle, &c, &s);

    float r[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    const int a = (axis + 1) % 3, b = (axis + 2) % 3;

    r[a][a] = c;
    r[a][b] = s;
    r[b][a] = vu_sub(0.0f, s);
    r[b][b] = c;
    float m[4][4], result[4][4];
    memcpy(m, G(in), sizeof m);

    /* Each row of m times the rotation, as v' = v r. */
    for (int i = 0; i < 4; i++) {
        /* Each column of the rotation, for one entry of the row. */
        for (int j = 0; j < 4; j++) {
            float sum = vu_mul(r[0][j], m[i][0]);

            sum = vu_madd(sum, r[1][j], m[i][1]);
            sum = vu_madd(sum, r[2][j], m[i][2]);
            result[i][j] = vu_madd(sum, r[3][j], m[i][3]);
        }
    }

    memcpy(G(out), result, sizeof result);
}

void openrac_lib_sceVu0RotMatrixZ(gaddr m0, gaddr m1, float rz) {
    rotate(m0, m1, 2, rz);
} /* sceVu0RotMatrixZ */

void openrac_lib_sceVu0RotMatrixX(gaddr m0, gaddr m1, float rx) {
    rotate(m0, m1, 0, rx);
} /* sceVu0RotMatrixX */

void openrac_lib_sceVu0RotMatrixY(gaddr m0, gaddr m1, float ry) {
    rotate(m0, m1, 1, ry);
} /* sceVu0RotMatrixY */
