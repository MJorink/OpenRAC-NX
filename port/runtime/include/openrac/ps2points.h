/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A collision mesh's points turned by a matrix and tested against a box, in the EE's floats
 * (openrac/ps2float.h), three lanes at a time: the loop Going Commando's line and sphere queries run
 * over every moby near them (port/game/rac2/host/collision_points.c). The bits are those of the
 * scalar loop below, which ps2points_test holds it to.
 *
 * For a thread in the game's float mode (rounding toward zero, denormals as zero), as the inline
 * functions of ps2float.h. */
#ifndef OPENRAC_PS2POINTS_H
#define OPENRAC_PS2POINTS_H

#include <stdint.h>
#include <string.h>

#include "openrac/ps2float.h"

#ifdef __aarch64__
#include <arm_neon.h>
#endif

/* A point as the mesh has it (the fourth halfword is not read as a coordinate), and as the triangle
 * loop reads it: the turned place and its outcode. Byte i of `outside`: 1 below lo[i], 2 above hi[i]. */
typedef struct { int16_t at[4]; } openrac_ps2_point;
typedef struct { float at[3]; uint32_t outside; } openrac_ps2_turned;

/* out = (rows[0] * x + rows[1] * y) + rows[2] * z, one value at a time, for any operands. */
static inline void openrac_ps2_turn_points_scalar(openrac_ps2_turned* out, const openrac_ps2_point* in, int count,
                                                  const float rows[3][3], const float lo[3], const float hi[3]) {
    for (int n = 0; n < count; n++) {
        const float x = (float)in[n].at[0], y = (float)in[n].at[1], z = (float)in[n].at[2];
        openrac_ps2_turned turned = {{0.0f, 0.0f, 0.0f}, 0};
        for (int i = 0; i < 3; i++) {
            float w = openrac_ps2_add_ee(openrac_ps2_mul_ee(rows[0][i], x), openrac_ps2_mul_ee(rows[1][i], y));
            w = openrac_ps2_add_ee(w, openrac_ps2_mul_ee(rows[2][i], z));
            const uint32_t below = openrac_ps2_bits_(openrac_ps2_sub_ee(w, lo[i])) >> 31;
            const uint32_t above = openrac_ps2_bits_(openrac_ps2_sub_ee(hi[i], w)) >> 31;
            turned.at[i] = w;
            turned.outside |= (below | above << 1) << (8 * i);
        }
        out[n] = turned;
    }
}

typedef float openrac_ps2_f4_ __attribute__((vector_size(16)));
typedef int32_t openrac_ps2_i4_ __attribute__((vector_size(16)));
typedef uint32_t openrac_ps2_u4_ __attribute__((vector_size(16)));

/* openrac_ps2_add_ee's sum in four lanes, for results it need not check: the operand with the smaller
 * exponent loses its bits more than one place below the other's last bit, all of them at 25. */
static inline openrac_ps2_f4_ openrac_ps2_add4_(openrac_ps2_f4_ a, openrac_ps2_f4_ b) {
    const openrac_ps2_u4_ x = (openrac_ps2_u4_)a, y = (openrac_ps2_u4_)b;
    const openrac_ps2_i4_ over = (openrac_ps2_i4_)((x >> 23) & 0xFF) - (openrac_ps2_i4_)((y >> 23) & 0xFF);
    const openrac_ps2_u4_ first = (openrac_ps2_u4_)(over > 0);  /* a has the larger exponent */
    const openrac_ps2_u4_ apart = ((openrac_ps2_u4_)over ^ ~first) - ~first;
    const openrac_ps2_u4_ large = (x & first) | (y & ~first), small = (y & first) | (x & ~first);
    const openrac_ps2_u4_ dropped = (apart + (openrac_ps2_u4_)(apart != 0)) & 31;  /* apart - 1, or 0 */
    const openrac_ps2_u4_ ones = {~0u, ~0u, ~0u, ~0u};
#ifdef __aarch64__
    const openrac_ps2_u4_ kept =
        (openrac_ps2_u4_)vshlq_u32((uint32x4_t)ones, (int32x4_t)dropped);
#else
    const openrac_ps2_u4_ kept = ones << dropped;
#endif
    const openrac_ps2_u4_ cut = small & kept & (openrac_ps2_u4_)(apart <= 24);
    return (openrac_ps2_f4_)large + (openrac_ps2_f4_)cut;
}

static inline int openrac_ps2_any4_(openrac_ps2_u4_ x) {
    uint64_t half[2];
    memcpy(half, &x, sizeof half);
    return (half[0] | half[1]) != 0;
}

/* The product's lanes that `differ`, one at a time. Out of line: one in a few dozen products. */
static __attribute__((noinline, unused)) openrac_ps2_f4_ openrac_ps2_mul4_lanes_(
    openrac_ps2_f4_ r, openrac_ps2_f4_ a, openrac_ps2_f4_ b, openrac_ps2_u4_ differ) {
    for (int i = 0; i < 4; i++) {
        if (differ[i] != 0) r[i] = openrac_ps2_mul(a[i], b[i]);
    }
    return r;
}

/* openrac_ps2_mul_ee's product in four lanes, for results whose size it need not check: the host's,
 * but for the lanes where the console's may be one place below (openrac_ps2_differs_; a zero is a
 * zero on both). The order of the factors counts. */
static inline openrac_ps2_f4_ openrac_ps2_mul4_(openrac_ps2_f4_ a, openrac_ps2_f4_ b) {
    const openrac_ps2_u4_ fraction = {0x7FFFFFu, 0x7FFFFFu, 0x7FFFFFu, 0x7FFFFFu};
    const openrac_ps2_u4_ y = (openrac_ps2_u4_)b & fraction;
    const openrac_ps2_u4_ product = (((openrac_ps2_u4_)a & fraction) | 0x800000u) * (y | 0x800000u);
    const openrac_ps2_f4_ r = a * b;
    const openrac_ps2_u4_ differ = (openrac_ps2_u4_)((product & 0x7F8000u) == 0)
                                   & (openrac_ps2_u4_)((y & 0xFFFFu) != 0)
                                   & (openrac_ps2_u4_)(((openrac_ps2_u4_)r << 1) != 0);
    return __builtin_expect(openrac_ps2_any4_(differ), 0) ? openrac_ps2_mul4_lanes_(r, a, b, differ) : r;
}

static inline openrac_ps2_f4_ openrac_ps2_all4_(float x) {
    const openrac_ps2_f4_ v = {x, x, x, x};
    return v;
}

/* Whether x lies in 2^-60 .. 2^60, by its exponent. */
static inline int openrac_ps2_middling_(float x) {
    return ((openrac_ps2_bits_(x) >> 23) & 0xFF) - 67u < 120u;
}

/* The same as the scalar loop. With every row value a zero or of a middling size, no product or sum
 * of the turn comes near the ends of the range: they are multiples of 2^-83 below 2^77, so the
 * size of the host's results needs no check. With the box's sides middling too (not zero), the sign of
 * w - lo is that of the comparison. Anything else goes one value at a time. */
static inline void openrac_ps2_turn_points(openrac_ps2_turned* out, const openrac_ps2_point* in, int count,
                                           const float rows[3][3], const float lo[3], const float hi[3]) {
    int plain = 1;
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) {
            plain &= openrac_ps2_bits_(rows[k][i]) << 1 == 0 || openrac_ps2_middling_(rows[k][i]);
        }
        plain &= openrac_ps2_middling_(lo[i]) && openrac_ps2_middling_(hi[i]);
    }
    if (!plain) {
        openrac_ps2_turn_points_scalar(out, in, count, rows, lo, hi);
        return;
    }
    const openrac_ps2_f4_ row0 = {rows[0][0], rows[0][1], rows[0][2], 0.0f};
    const openrac_ps2_f4_ row1 = {rows[1][0], rows[1][1], rows[1][2], 0.0f};
    const openrac_ps2_f4_ row2 = {rows[2][0], rows[2][1], rows[2][2], 0.0f};
    const openrac_ps2_f4_ low = {lo[0], lo[1], lo[2], 0.0f}, high = {hi[0], hi[1], hi[2], 0.0f};
    const openrac_ps2_u4_ below = {0x1u, 0x100u, 0x10000u, 0u}, above = {0x2u, 0x200u, 0x20000u, 0u};
    for (int n = 0; n < count; n++) {
        const openrac_ps2_f4_ px = openrac_ps2_mul4_(row0, openrac_ps2_all4_((float)in[n].at[0]));
        const openrac_ps2_f4_ py = openrac_ps2_mul4_(row1, openrac_ps2_all4_((float)in[n].at[1]));
        const openrac_ps2_f4_ pz = openrac_ps2_mul4_(row2, openrac_ps2_all4_((float)in[n].at[2]));
        const openrac_ps2_f4_ w = openrac_ps2_add4_(openrac_ps2_add4_(px, py), pz);
        const openrac_ps2_u4_ codes =
            ((openrac_ps2_u4_)(w < low) & below) | ((openrac_ps2_u4_)(w > high) & above);
#ifdef __aarch64__
        const uint32_t outside = vaddvq_u32((uint32x4_t)codes);
#else
        const uint32_t outside = codes[0] | codes[1] | codes[2];
#endif
        openrac_ps2_u4_ turned = (openrac_ps2_u4_)w;
        turned[3] = outside;
        memcpy(&out[n], &turned, sizeof turned);
    }
}

#endif /* OPENRAC_PS2POINTS_H */
