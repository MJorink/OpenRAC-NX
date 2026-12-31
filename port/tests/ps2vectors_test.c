/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * openrac/ps2vectors.h: each function has the bits of the game's own steps in the software model
 * (openrac/ps2float.h), or says that it did nothing. */
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openrac/ee.h"
#include "openrac/ps2vectors.h"

#define ADD openrac_ps2_add
#define SUB openrac_ps2_sub
#define MUL openrac_ps2_mul

static uint32_t state = 2463534242u;
static uint32_t some_bits(void) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

/* Any sign and mantissa with an exponent of first .. first + span - 1; one in eight is a zero, one in
 * eight a power of two. */
static float some_float(uint32_t first, uint32_t span) {
    uint32_t u = some_bits();
    const uint32_t exponent = first + (some_bits() >> 8) % span, kind = some_bits() % 8;
    if (kind == 1) u &= 0x80000000u;
    return openrac_ps2_float_((u & 0x807FFFFFu) | (kind == 0 ? 0u : exponent << 23));
}

/* The game's steps (func_00283788's loop and its kin): row r of `rows` rows times v's first `terms`. */
static void turned(float out[4], const float* m, const float v[4], int terms) {
    for (int j = 0; j < 4; j++) {
        float acc = ADD(MUL(m[j], v[0]), MUL(m[4 + j], v[1]));
        acc = ADD(acc, MUL(m[8 + j], v[2]));
        out[j] = terms == 4 ? ADD(acc, MUL(m[12 + j], v[3])) : acc;
    }
}

/* func_002833F0, with what its locals are left holding. */
static void angles_rows(openrac_ps2_angle_steps* left_in, const float in[3]) {
    float (*r)[4] = left_in->rows;
    const float half = openrac_ps2_float_(0x3FC90FDAu), pi = openrac_ps2_float_(0x40490FDAu),
                less_pi = openrac_ps2_float_(0xC0490FDAu);
    const uint32_t terms[4] = {0xBE2AAAA4u, 0x3C08873Eu, 0xB94FB21Du, 0x362E9C14u};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++) r[i][j] = i == j ? 1.0f : 0.0f;
    for (int step = 0; step < 3; step++) {
        float sc[2], m[3][4] = {{0}};
        if ((openrac_ps2_bits_(in[step]) & 0x7F800000u) == 0) continue;
        for (int n = 0; n < 2; n++) {
            float x = n == 0 ? in[step] : ADD(in[step], half);
            float t = SUB(pi, x);
            if (!openrac_ps2_lt(t, x)) t = x;
            x = SUB(less_pi, x);
            if (openrac_ps2_gt(t, x)) x = t;
            const float x2 = MUL(x, x);
            float power = x, acc = MUL(x, 1.0f);
            for (int k = 0; k < 4; k++) {
                power = MUL(power, x2);
                acc = ADD(acc, MUL(power, openrac_ps2_float_(terms[k])));
            }
            sc[n] = acc;
        }
        memcpy(left_in->sine_cosine, sc, sizeof sc);
        const float s = ADD(0.0f, sc[0]), c = ADD(0.0f, sc[1]), less = SUB(0.0f, sc[0]);
        if (step == 0) {
            r[1][1] = c, r[1][2] = s, r[2][2] = c, r[2][1] = less;
            continue;
        }
        if (step == 1) {
            m[0][0] = c, m[0][2] = less, m[1][1] = 1.0f, m[2][0] = s, m[2][2] = c;
        } else {
            m[0][0] = c, m[0][1] = s, m[1][0] = less, m[1][1] = c, m[2][2] = 1.0f;
        }
        memcpy(left_in->turn, m, sizeof m);
        for (int i = 0; i < 3; i++) {
            float row[4];
            turned(row, m[0], r[i], 3);
            memcpy(r[i], row, sizeof row);
            memcpy(left_in->row, row, sizeof row);
        }
    }
}

static int done, left;

/* A function that did nothing must have left its output alone. */
static int wrong(int did, const float* got, const float* want, const float* before, size_t floats) {
    if (did) done++;
    else left++;
    return memcmp(got, did ? want : before, floats * sizeof(float)) != 0;
}

static int round_differs(uint32_t first, uint32_t span) {
    float m[16], b[16], want[16], before[16], got[16];
    int bad = 0;
    for (int i = 0; i < 16; i++) {
        m[i] = some_float(first, span);
        b[i] = some_float(first, span);
        before[i] = some_float(first, span);
    }
    memcpy(want, m, sizeof want);
    for (int i = 0; i < 3; i++) want[i] = ADD(m[i], b[i]);
    memcpy(got, before, sizeof got);
    bad += wrong(openrac_ps2_vector_sum(got, m, b), got, want, before, 4);
    for (int i = 0; i < 3; i++) want[i] = MUL(m[i], b[0]);
    memcpy(got, before, sizeof got);
    bad += wrong(openrac_ps2_vector_scaled(got, m, b[0]), got, want, before, 4);
    turned(want, m, b, 3);
    for (int j = 0; j < 4; j++) want[j] = ADD(want[j], MUL(j == 3 ? 1.0f : 0.0f, b[3]));
    memcpy(got, before, sizeof got);
    bad += wrong(openrac_ps2_direction_turned(got, b, m), got, want, before, 4);
    for (int i = 0; i < 3; i++) turned(want + 4 * i, m, b + 4 * i, 3);
    memcpy(got, before, sizeof got);
    bad += wrong(openrac_ps2_rotation_product(got, m, b), got, want, before, 12);
    for (int i = 0; i < 4; i++) turned(want + 4 * i, m, b + 4 * i, 4);
    memcpy(got, before, sizeof got);
    bad += wrong(openrac_ps2_vectors_turned(got, b, 4, m), got, want, before, 16);
    /* Over its own operand. */
    memcpy(got, m, sizeof got);
    bad += wrong(openrac_ps2_vectors_turned(got, b, 4, got), got, want, m, 16);
    openrac_ps2_angle_steps steps, got_steps;
    memset(&steps, 0x55, sizeof steps);
    got_steps = steps;
    angles_rows(&steps, b);
    memcpy(got, before, sizeof got);
    const int did = openrac_ps2_angles_rotation(got, b, &got_steps);
    bad += wrong(did, got, steps.rows[0], before, 12);
    bad += did && memcmp(&got_steps, &steps, sizeof steps) != 0;
    return bad;
}

int main(void) {
    int failures = 0;
    fenv_t saved;
    fegetenv(&saved);
    openrac_ee_float_mode(0, 0);
    /* A game's matrices, places and angles. */
    for (int i = 0; i < 200000; i++) failures += round_differs(106, 25);
    if (left != 0) failures++;
    printf("game values: %d done, %d left\n", done, left);
    /* Tiny ones, the edge of what is taken, and any at all. */
    for (int i = 0; i < 100000; i++) {
        failures += round_differs(1, 80);
        failures += round_differs(120, 40);
        failures += round_differs(180, 9);
        failures += round_differs(0, 256);
    }
    fesetenv(&saved);
    if (failures != 0) {
        fprintf(stderr, "%d differ\n", failures);
        return 1;
    }
    return 0;
}
