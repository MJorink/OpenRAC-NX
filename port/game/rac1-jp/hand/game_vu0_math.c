/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Ratchet & Clank (PAL): the game's arctangent, lengths and reflection, in C.
 *
 * Retail runs these on the vector unit. The decompilation's own C for them
 * gives the same numbers to a last bit; here every product and sum is the
 * retail one, in its order, so the bits agree too. A sum's third and later
 * terms go in as 1 * term (vmaddbc with a lane of ones), and on the EE that
 * product can be one place below the term: the ones are not to be tidied away.
 */
#include "common.h"

/* The console's square root, and `a` over the square root of `b` as its one operation. */
float openrac_sqrt(float x);
float openrac_rsqrt(float a, float b);

extern float D_001DE4A0[]; /* the arctangent's eight coefficients, for t to t^15 */
extern float D_001DE4C0[]; /* a (factor, offset) pair per octant */

/* The sign bit of a float, which retail's bltz on the word tests: set for -0 too. */
static __inline__ unsigned sign_of(float f) {
    return *(unsigned *)&f >> 31;
}

/* x + y + z as the vector unit adds the lanes of a product. */
static __inline__ float lanes_sum(float x, float y, float z) {
    return (x + y) + 1.0f * z;
}

/* The angle of (x, y): pi/4 plus an odd series in (small - big) / (small + big), then turned into
 * the octant; 0 for (0, 0). */
float func_001FB180(float x, float y) {
    const float ax = __builtin_fabsf(x), ay = __builtin_fabsf(y);
    const unsigned swapped = sign_of(ax - ay);
    const float small = swapped ? ax : ay, big = swapped ? ay : ax;
    const float *low = D_001DE4A0, *high = D_001DE4A0 + 4;
    const float *octant = D_001DE4C0 + 2 * (swapped + 2 * sign_of(y) + 4 * sign_of(x));
    float t, t2, t3, t4, t5, t8;
    float w, w2, w4, t7;
    float sum;

    if (big <= 0.0f) {
        return 0.0f;
    }

    t = (small - big) / (small + big);
    t2 = t * t;
    t4 = t2 * t2;
    t8 = t4 * t4;
    t3 = (0.0f + t) * t2;
    t5 = (0.0f + t) * t4;

    /* The fourth lane starts from 1 * t, which is not always t, and has its own powers. */
    w = 1.0f * t;
    w2 = w * w;
    w4 = w2 * w2;
    t7 = w * w4 * w2;

    sum = t * low[0] + t3 * low[1];
    sum = sum + 1.0f * (t5 * low[2]);
    sum = sum + 1.0f * (t7 * low[3]);
    sum = sum + 1.0f * (t * t8 * high[0]);
    sum = sum + 1.0f * (t3 * t8 * high[1]);
    sum = sum + 1.0f * (t5 * t8 * high[2]);
    sum = sum + 1.0f * (t7 * (w4 * w4) * high[3]);

    return (0.78539819f + sum) * octant[0] + octant[1];
}

/* out = a / s in x, y and z, through 1 / s (vdiv, vmulq); w is a's. */
void func_L00_00200278(float *out, float *a, float s) {
    const float scale = 1.0f / s;
    const float x = a[0], y = a[1], z = a[2];
    const unsigned w = ((unsigned *)a)[3];

    out[0] = x * scale;
    out[1] = y * scale;
    out[2] = z * scale;
    ((unsigned *)out)[3] = w;
}

/* The squared length of v. */
float func_L00_00200330(float *v) {
    return lanes_sum(v[0] * v[0], v[1] * v[1], v[2] * v[2]);
}

/* out = a mirrored by the plane whose normal is b (any length), when a goes into the plane;
 * otherwise out = a. */
void func_L00_00200560(float *out, float *a, float *b) {
    const float nx = 0.0f - a[0], ny = 0.0f - a[1], nz = 0.0f - a[2];
    const float scale =
        openrac_rsqrt(1.0f, lanes_sum(b[0] * b[0], b[1] * b[1], b[2] * b[2]));
    const float bx = b[0] * scale, by = b[1] * scale, bz = b[2] * scale;
    const float along = lanes_sum(nx * bx, ny * by, nz * bz);
    const unsigned w = ((unsigned *)a)[3];
    float x, y, z;

    if (sign_of(along)) {
        x = a[0];
        y = a[1];
        z = a[2];
    } else {
        x = bx * along - nx;
        y = by * along - ny;
        z = bz * along - nz;
        x = nx + (x + x);
        y = ny + (y + y);
        z = nz + (z + z);
    }

    out[0] = x;
    out[1] = y;
    out[2] = z;
    ((unsigned *)out)[3] = w;
}

/* The gap between two spheres (x, y, z, radius), over 1024: negative when they overlap. */
float func_L00_002523C8(float *a, float *b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    const float apart = openrac_sqrt(lanes_sum(dx * dx, dy * dy, dz * dz));

    return 0.0009765625f * apart - 0.0009765625f * (a[3] + b[3]);
}
