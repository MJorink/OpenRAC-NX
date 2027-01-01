/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The vector unit's instructions on one lane, for host C written from a
 * game's VU0 code: short names for the console's arithmetic
 * (openrac/ps2float.h). Keep the factors in the instruction's order, as
 * a * b and b * a can differ in the last bit. A factor of 1 counts too: the
 * product 1 * b can be one place below b, while a * 1 is a. */
#ifndef OPENRAC_GAME_COMMON_LIB_VU_OPS_H
#define OPENRAC_GAME_COMMON_LIB_VU_OPS_H

#include "openrac/ps2float.h"

/* vadd: a + b. */
static inline float vu_add(float a, float b) {
    return openrac_ps2_add(a, b);
}

/* vsub: a - b. */
static inline float vu_sub(float a, float b) {
    return openrac_ps2_sub(a, b);
}

/* vmul: a * b. */
static inline float vu_mul(float a, float b) {
    return openrac_ps2_mul(a, b);
}

/* vmadd: acc + a * b, the product cut first. */
static inline float vu_madd(float acc, float a, float b) {
    return vu_add(acc, vu_mul(a, b));
}

/* vmsub: acc - a * b, the product cut first. */
static inline float vu_msub(float acc, float a, float b) {
    return vu_sub(acc, vu_mul(a, b));
}

/* The squared length of v as the games' code sums it: x and y, then z times 1 (vaddabcy,
 * vmaddbcz with a lane of ones), which can lose z's last bit. */
static inline float vu_length2_madd(const float v[3]) {
    const float x2 = vu_mul(v[0], v[0]), y2 = vu_mul(v[1], v[1]), z2 = vu_mul(v[2], v[2]);

    return vu_madd(vu_add(x2, y2), 1.0f, z2);
}

/* sceVu0Normalize on x, y and z: v times 1 / sqrt(x^2 + y^2 + z^2) (vmul, two vadd, vsqrt, vdiv,
 * vmulq). A zero vector stays zero: the unit divides by zero to its largest number. */
static inline void vu_normalize(float out[3], const float v[3]) {
    const float x2 = vu_mul(v[0], v[0]), y2 = vu_mul(v[1], v[1]), z2 = vu_mul(v[2], v[2]);
    const float q = openrac_ps2_div(1.0f, openrac_ps2_sqrt(vu_add(vu_add(x2, y2), z2)));

    /* The three lanes are scaled on their own. */
    for (int i = 0; i < 3; ++i) {
        out[i] = vu_mul(v[i], q);
    }
}

#endif
