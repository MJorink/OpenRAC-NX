/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * openrac/ps2points.h: the turned points and their outcodes have the bits of the EE's arithmetic in
 * software (openrac/ps2float.h), for a game's matrices and for any. */
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openrac/ee.h"
#include "openrac/ps2points.h"

enum { POINTS = 64, FULL_RANGE_ROUNDS = 2000, GAME_ROUNDS = 6000 };

static uint32_t state = 2463534242u;
static uint32_t some_bits(void) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static uint32_t bits(float x) {
    uint32_t u;
    memcpy(&u, &x, 4);
    return u;
}

static float from_bits(uint32_t u) {
    float x;
    memcpy(&x, &u, 4);
    return x;
}

/* Any sign and mantissa with an exponent of first .. first + span - 1; one in eight is a zero. */
static float some_float(uint32_t first, uint32_t span) {
    const uint32_t u = some_bits();
    const uint32_t exponent = first + (some_bits() >> 8) % span;
    return from_bits((u & 0x807FFFFFu) | (some_bits() % 8 == 0 ? 0u : exponent << 23));
}

/* The loop as the functions compute it, one call an operation. */
static void expected(openrac_ps2_turned* out, const openrac_ps2_point* in, const float rows[3][3],
                     const float lo[3], const float hi[3]) {
    for (int n = 0; n < POINTS; n++) {
        out[n].outside = 0;
        for (int i = 0; i < 3; i++) {
            float w = openrac_ps2_mul(rows[0][i], openrac_ps2_itof(in[n].at[0]));
            w = openrac_ps2_add(w, openrac_ps2_mul(rows[1][i], openrac_ps2_itof(in[n].at[1])));
            w = openrac_ps2_add(w, openrac_ps2_mul(rows[2][i], openrac_ps2_itof(in[n].at[2])));
            out[n].at[i] = w;
            if (bits(openrac_ps2_sub(w, lo[i])) >> 31) out[n].outside |= 1u << (8 * i);
            if (bits(openrac_ps2_sub(hi[i], w)) >> 31) out[n].outside |= 2u << (8 * i);
        }
    }
}

static int round_differs(uint32_t first, uint32_t span, uint32_t box_first, uint32_t box_span) {
    openrac_ps2_point in[POINTS];
    openrac_ps2_turned want[POINTS], got[POINTS], scalar[POINTS];
    float rows[3][3], lo[3], hi[3];
    for (int n = 0; n < POINTS; n++) {
        for (int i = 0; i < 4; i++) {
            const uint32_t u = some_bits();
            in[n].at[i] = (int16_t)(u % 8 == 0 ? 0 : (int32_t)(u >> 16) >> (u >> 3 & 7));
        }
    }
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < 3; k++) rows[k][i] = some_float(first, span);
        lo[i] = some_float(box_first, box_span);
        hi[i] = some_float(box_first, box_span);
    }
    expected(want, in, rows, lo, hi);
    /* A side exactly at a point: neither below nor above. */
    lo[0] = want[1].at[0];
    hi[1] = want[2].at[1];
    expected(want, in, rows, lo, hi);
    openrac_ps2_turn_points(got, in, POINTS, (const float(*)[3])rows, lo, hi);
    openrac_ps2_turn_points_scalar(scalar, in, POINTS, (const float(*)[3])rows, lo, hi);
    return memcmp(want, got, sizeof want) != 0 || memcmp(want, scalar, sizeof want) != 0;
}

int main(void) {
    int failures = 0;
    fenv_t saved;
    fegetenv(&saved);
    openrac_ee_float_mode(0, 0);
    /* A moby's rows (scale times a rotation) and a box in the query's units. */
    for (int i = 0; i < GAME_ROUNDS; i++) failures += round_differs(100, 34, 120, 24);
    /* The edges of the range the lanes take, and any exponents at all. */
    for (int i = 0; i < FULL_RANGE_ROUNDS; i++) {
        failures += round_differs(64, 6, 64, 6);
        failures += round_differs(180, 10, 180, 10);
        failures += round_differs(0, 256, 0, 256);
    }
    fesetenv(&saved);
    if (failures != 0) {
        fprintf(stderr, "%d round(s) differ\n", failures);
        return 1;
    }
    return 0;
}
