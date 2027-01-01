/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Going Commando's small vector and matrix functions (the VU0 macro-mode library at 0x282CC0..),
 * in the EE's floats (openrac/ps2float.h), four lanes at a time: the game calls them for every moby
 * and particle (port/game/rac2/host/vector_math.c). The bits are those of the game's own steps, which
 * ps2vectors_test holds them to.
 *
 * Each says whether it did it: 0, with nothing written, for an operand so large that a sum could come
 * near the top of the range, where the host's floats end and the EE's go on. A result too small is a
 * zero of its sign on both. Every operand is read before anything is written, so they may overlap.
 *
 * For a thread in the game's float mode (rounding toward zero, denormals as zero), as the inline
 * functions of ps2float.h. */
#ifndef OPENRAC_PS2VECTORS_H
#define OPENRAC_PS2VECTORS_H

#include <stdint.h>
#include <string.h>

#include "openrac/ps2points.h"

static inline openrac_ps2_f4_ openrac_ps2_load4_(const float* p) {
    openrac_ps2_f4_ v;
    memcpy(&v, p, sizeof v);
    return v;
}

/* Lanes of 2^60 and more, by their bits: products of two below it and sums of four such stay far
 * under the top of the range. */
static inline openrac_ps2_u4_ openrac_ps2_large4_(openrac_ps2_f4_ x) {
    return (openrac_ps2_u4_)(((openrac_ps2_u4_)x << 1) >= (187u << 24));
}

/* (r0 * x + r1 * y) + r2 * z. */
static inline openrac_ps2_f4_ openrac_ps2_three4_(openrac_ps2_f4_ r0, openrac_ps2_f4_ r1, openrac_ps2_f4_ r2,
                                                  float x, float y, float z) {
    return openrac_ps2_add4_(openrac_ps2_add4_(openrac_ps2_mul4_(r0, openrac_ps2_all4_(x)),
                                               openrac_ps2_mul4_(r1, openrac_ps2_all4_(y))),
                             openrac_ps2_mul4_(r2, openrac_ps2_all4_(z)));
}

/* The first three lanes of v, the fourth's bits from w. */
static inline openrac_ps2_f4_ openrac_ps2_keep_w4_(openrac_ps2_f4_ v, openrac_ps2_f4_ w) {
    const openrac_ps2_u4_ xyz = {~0u, ~0u, ~0u, 0u};
    return (openrac_ps2_f4_)(((openrac_ps2_u4_)v & xyz) | ((openrac_ps2_u4_)w & ~xyz));
}

static inline openrac_ps2_u4_ openrac_ps2_large3_(openrac_ps2_f4_ x) {
    const openrac_ps2_u4_ xyz = {~0u, ~0u, ~0u, 0u};
    return openrac_ps2_large4_(x) & xyz;
}

/* a + b in x, y and z, a's w as it is. b's w is not read as a number. */
static inline int openrac_ps2_vector_sum(float dst[4], const float a[4], const float b[3]) {
    const openrac_ps2_f4_ p = openrac_ps2_load4_(a), q = {b[0], b[1], b[2], 0.0f};
    if (openrac_ps2_any4_(openrac_ps2_large3_(p) | openrac_ps2_large3_(q))) return 0;
    const openrac_ps2_f4_ r = openrac_ps2_keep_w4_(openrac_ps2_add4_(p, q), p);
    memcpy(dst, &r, sizeof r);
    return 1;
}

/* a * s in x, y and z, a's w as it is. */
static inline int openrac_ps2_vector_scaled(float dst[4], const float a[4], float s) {
    const openrac_ps2_f4_ p = openrac_ps2_load4_(a), by = openrac_ps2_all4_(s);
    if (openrac_ps2_any4_(openrac_ps2_large3_(p) | openrac_ps2_large4_(by))) return 0;
    const openrac_ps2_f4_ r = openrac_ps2_keep_w4_(openrac_ps2_mul4_(p, by), p);
    memcpy(dst, &r, sizeof r);
    return 1;
}

/* v through the matrix's first three rows, and its w times (0, 0, 0, 1). */
static inline int openrac_ps2_direction_turned(float dst[4], const float v[4], const float m[12]) {
    const openrac_ps2_f4_ p = openrac_ps2_load4_(v), r0 = openrac_ps2_load4_(m),
                          r1 = openrac_ps2_load4_(m + 4), r2 = openrac_ps2_load4_(m + 8);
    const openrac_ps2_f4_ last = {0.0f, 0.0f, 0.0f, 1.0f};
    if (openrac_ps2_any4_(openrac_ps2_large4_(p) | openrac_ps2_large4_(r0) | openrac_ps2_large4_(r1)
                          | openrac_ps2_large4_(r2)))
        return 0;
    const openrac_ps2_f4_ r = openrac_ps2_add4_(openrac_ps2_three4_(r0, r1, r2, p[0], p[1], p[2]),
                                                openrac_ps2_mul4_(last, openrac_ps2_all4_(p[3])));
    memcpy(dst, &r, sizeof r);
    return 1;
}

/* Each of `count` vectors (4 at most) through the matrix's four rows. */
static inline int openrac_ps2_vectors_turned(float* dst, const float* v, int count, const float m[16]) {
    const openrac_ps2_f4_ r0 = openrac_ps2_load4_(m), r1 = openrac_ps2_load4_(m + 4),
                          r2 = openrac_ps2_load4_(m + 8), r3 = openrac_ps2_load4_(m + 12);
    openrac_ps2_f4_ out[4];
    openrac_ps2_u4_ large =
        openrac_ps2_large4_(r0) | openrac_ps2_large4_(r1) | openrac_ps2_large4_(r2) | openrac_ps2_large4_(r3);
    for (int i = 0; i < count; i++) {
        const openrac_ps2_f4_ p = openrac_ps2_load4_(v + 4 * i);
        large |= openrac_ps2_large4_(p);
        out[i] = openrac_ps2_add4_(openrac_ps2_three4_(r0, r1, r2, p[0], p[1], p[2]), openrac_ps2_mul4_(r3, openrac_ps2_all4_(p[3])));
    }
    if (openrac_ps2_any4_(large)) return 0;
    memcpy(dst, out, (size_t)count * sizeof out[0]);
    return 1;
}

/* Three rows of q through the first three of p; q's fourth column is not read. */
static inline int openrac_ps2_rotation_product(float dst[12], const float p[12], const float q[12]) {
    const openrac_ps2_f4_ r0 = openrac_ps2_load4_(p), r1 = openrac_ps2_load4_(p + 4),
                          r2 = openrac_ps2_load4_(p + 8);
    openrac_ps2_f4_ out[3];
    openrac_ps2_u4_ large = openrac_ps2_large4_(r0) | openrac_ps2_large4_(r1) | openrac_ps2_large4_(r2);
    for (int i = 0; i < 3; i++) {
        const openrac_ps2_f4_ v = {q[4 * i], q[4 * i + 1], q[4 * i + 2], 0.0f};
        large |= openrac_ps2_large4_(v);
        out[i] = openrac_ps2_three4_(r0, r1, r2, v[0], v[1], v[2]);
    }
    if (openrac_ps2_any4_(large)) return 0;
    memcpy(dst, out, sizeof out);
    return 1;
}

/* The microprogram's sine of each lane: the angle brought within a quarter turn, x + the terms of
 * x^3, x^5, x^7 and x^9. */
static inline openrac_ps2_f4_ openrac_ps2_sine4_(openrac_ps2_f4_ x) {
    const openrac_ps2_u4_ pi = {0x40490FDAu, 0x40490FDAu, 0x40490FDAu, 0x40490FDAu};
    const openrac_ps2_u4_ sign = {0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u};
    const openrac_ps2_f4_ minus = (openrac_ps2_f4_)((openrac_ps2_u4_)x ^ sign);
    const openrac_ps2_f4_ t = openrac_ps2_add4_((openrac_ps2_f4_)pi, minus);
    const openrac_ps2_u4_ less = (openrac_ps2_u4_)(t < x);
    const openrac_ps2_u4_ near = ((openrac_ps2_u4_)t & less) | ((openrac_ps2_u4_)x & ~less);
    const openrac_ps2_f4_ u = openrac_ps2_add4_((openrac_ps2_f4_)(pi ^ sign), minus);
    const openrac_ps2_u4_ more = (openrac_ps2_u4_)((openrac_ps2_f4_)near > u);
    const openrac_ps2_f4_ a = (openrac_ps2_f4_)((near & more) | ((openrac_ps2_u4_)u & ~more));
    const openrac_ps2_f4_ a2 = openrac_ps2_mul4_(a, a), a3 = openrac_ps2_mul4_(a, a2),
                          a5 = openrac_ps2_mul4_(a3, a2), a7 = openrac_ps2_mul4_(a5, a2),
                          a9 = openrac_ps2_mul4_(a7, a2);
    openrac_ps2_f4_ r = openrac_ps2_add4_(a, openrac_ps2_mul4_(a3, openrac_ps2_all4_(openrac_ps2_float_(0xBE2AAAA4u))));
    r = openrac_ps2_add4_(r, openrac_ps2_mul4_(a5, openrac_ps2_all4_(openrac_ps2_float_(0x3C08873Eu))));
    r = openrac_ps2_add4_(r, openrac_ps2_mul4_(a7, openrac_ps2_all4_(openrac_ps2_float_(0xB94FB21Du))));
    return openrac_ps2_add4_(r, openrac_ps2_mul4_(a9, openrac_ps2_all4_(openrac_ps2_float_(0x362E9C14u))));
}

/* What the game's steps hold when openrac_ps2_angles_rotation is done, in the order of their frame: the
 * rows, the last turn about y or z and the last row through it, the last sine and cosine. A step left
 * out leaves its own as they were. */
typedef struct { float rows[3][4], turn[3][4], row[4], sine_cosine[2]; } openrac_ps2_angle_steps;

/* The rows of the turn by `angles` about x, then y, then z (an angle of 0 leaves its turn out).
 * 0 too for an angle of 16 and more: the terms of three such turns multiply past the range. */
static inline int openrac_ps2_angles_rotation(float dst[12], const float angles[3],
                                              openrac_ps2_angle_steps* steps) {
    const float quarter = openrac_ps2_float_(0x3FC90FDAu);
    const openrac_ps2_f4_ in = {angles[0], angles[1], angles[2], 0.0f};
    if (openrac_ps2_any4_((openrac_ps2_u4_)(((openrac_ps2_u4_)in << 1) >= (131u << 24)))) return 0;
    const openrac_ps2_f4_ zero = {0.0f, 0.0f, 0.0f, 0.0f};
    const openrac_ps2_f4_ sines = openrac_ps2_sine4_(in);
    const openrac_ps2_f4_ cosines = openrac_ps2_sine4_(openrac_ps2_add4_(in, openrac_ps2_all4_(quarter)));
    const openrac_ps2_f4_ sine = zero + sines, cosine = zero + cosines;
    const openrac_ps2_f4_ minus = zero - sine;
    openrac_ps2_f4_ r[3] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
    for (int step = 0; step < 3; step++) {
        if ((openrac_ps2_bits_(angles[step]) & 0x7F800000u) == 0) continue;
        const float s = sine[step], c = cosine[step], n = minus[step];
        steps->sine_cosine[0] = sines[step];
        steps->sine_cosine[1] = cosines[step];
        if (step == 0) {
            const openrac_ps2_f4_ y = {0.0f, c, s, 0.0f}, z = {0.0f, n, c, 0.0f};
            r[1] = y;
            r[2] = z;
            continue;
        }
        const openrac_ps2_f4_ y[3] = {{c, 0.0f, n, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {s, 0.0f, c, 0.0f}};
        const openrac_ps2_f4_ z[3] = {{c, s, 0.0f, 0.0f}, {n, c, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
        const openrac_ps2_f4_* m = step == 1 ? y : z;
        for (int i = 0; i < 3; i++) r[i] = openrac_ps2_three4_(m[0], m[1], m[2], r[i][0], r[i][1], r[i][2]);
        memcpy(steps->turn, m, sizeof steps->turn);
        memcpy(steps->row, &r[2], sizeof steps->row);
    }
    memcpy(steps->rows, r, sizeof r);
    memcpy(dst, r, sizeof r);
    return 1;
}

#endif /* OPENRAC_PS2VECTORS_H */
