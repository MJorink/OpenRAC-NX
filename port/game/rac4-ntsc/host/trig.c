/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked VU0 scalar trigonometry, reconstructed from its retail patch.
 * The VIF MPG packet at 0x0010F1E0 loads 148 instruction pairs at 0xB10.
 * Entry 0xC78 shifts x by pi/2; 0xC88 evaluates the sine polynomial.
 * This is a native implementation, not a matching claim
 * (common/lib/vu0_sine.h).
 */
#include "game/common/lib/vu0_sine.h"
#include "openrac/guest.h"
#include "openrac/ps2float.h"

/* The patch's constants (its LOI pairs), as numbers: pi/2 at 0xC78 (0x3FC90FDB), pi at 0xC88
 * (0x40490FDB), and c7, c9, c3, c5 at 0xCC0, 0xCC8, 0xCD0, 0xCE0 (0xB94FB21F, 0x362E9C14,
 * 0xBE2AAAA4, 0x3C08873E). It has no -pi of its own: pi negated. */
static const openrac_vu0_sine_program program = {
    .half_pi = 0x1.921fb6p+0f,
    .pi = 0x1.921fb6p+1f,
    .minus_pi = -0x1.921fb6p+1f,
    .series = {-0x1.555548p-3f, 0x1.110e7cp-7f, -0x1.9f643ep-13f, 0x1.5d3828p-19f},
    /* In the EE's arithmetic: the program's numbers bit for bit, and an angle that is a NaN to the host is large. */
    .order = OPENRAC_VU0_SINE_HALVES_EE,
};

/* Returns the cosine of `angle` (radians) as the game's VU0 routine computes it. */
float func_00453928(float angle) {
    return openrac_vu0_cosine(&program, angle);
}

/* Returns the sine of `angle` (radians) as the game's VU0 routine computes it. */
float func_00453940(float angle) {
    return openrac_vu0_sine(&program, angle);
}

/* The camera's Z turn writes back to game memory. Keep it independent of the host's sinf
 * and cosf. Like hand/core_13C5C0.c, use 0013C4A0's series and order of operations. */
void func_0013C518(gaddr out, gaddr in, float angle) {
    const float* k = G(0x00167C70u);
    const int negative = openrac_ps2_lt(angle, 0.0f);
    const float x = negative ? openrac_ps2_add(program.half_pi, angle)
                             : openrac_ps2_sub(program.half_pi, angle);
    const float square = openrac_ps2_mul(x, x);
    float cosine = openrac_ps2_add(0.0f, x);

    /* The coefficients run from degree nine down to three. Accumulate in ascending order. */
    for (int i = 3; i >= 0; --i) {
        float term = openrac_ps2_mul(k[i], x);
        for (int j = i; j < 4; ++j) {
            term = openrac_ps2_mul(term, square);
        }
        cosine = openrac_ps2_add(cosine, term);
    }

    const float root = openrac_ps2_sqrt(openrac_ps2_sub(1.0f, openrac_ps2_mul(cosine, cosine)));
    const float sine = negative ? openrac_ps2_sub(0.0f, root) : root;
    const float turn[4][4] = {
        {cosine, sine, 0, 0},
        {openrac_ps2_sub(0.0f, sine), cosine, 0, 0},
        {0, 0, 1, 0},
        {0, 0, 0, 1},
    };

    /* Each row can be turned in place. The quadword loads and stores ignore the low bits. */
    for (unsigned row = 0; row < 4; ++row) {
        float v[4];
        memcpy(v, G((in & ~15u) + row * 16u), sizeof v);
        float* result = G((out & ~15u) + row * 16u);
        for (unsigned col = 0; col < 4; ++col) {
            float sum = openrac_ps2_mul(turn[0][col], v[0]);
            for (unsigned i = 1; i < 4; ++i) {
                sum = openrac_ps2_add(sum, openrac_ps2_mul(turn[i][col], v[i]));
            }
            result[col] = sum;
        }
    }
}
