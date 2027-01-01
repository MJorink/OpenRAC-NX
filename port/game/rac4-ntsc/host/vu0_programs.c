/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's resident VU0 programs as native functions.
 *
 * At start-up the game sends VU0 148 instruction pairs at 0xB10 (the packet at 0x0010F1E0,
 * func_0015A078). Its vector helpers move an argument into $vf15, start an entry with vcallms and
 * read $vf15, or $vf27 to $vf29, back. The port has no VU0 to run them: what each entry computes is
 * a function here on those registers' values (hostgen.json asm "vu0_programs" names the entries),
 * and only the registers a caller reads are written: the accumulator is one of them after a sine, since
 * the quaternion from one direction to another (func_00422320, func_004EA8D0 and two more) starts its cross
 * product before the sine and ends it with what the program left there.
 *
 * The constants are the program's LOI immediates, as numbers. Each entry is Up Your Arsenal's of the
 * same work (rac3-pal/host/trig.c), whose program has it at another address. */
#include <string.h>

#include "game/common/lib/ee_number.h"
#include "game/common/lib/vu0_sine.h"
#include "openrac/ee.h"
#include "openrac/guest.h"
#include "openrac/ps2float.h"

#define PI 0x1.921fb6p+1f
#define SERIES {-0x1.555548p-3f, 0x1.110e7cp-7f, -0x1.9f643ep-13f, 0x1.5d3828p-19f}

/* The sine of the lanes x, y and z: the fold into [-pi/2, pi/2], then the series in two halves. */
static const openrac_vu0_sine_program kSine = {
    .half_pi = 0x1.921fb6p+0f,
    .pi = PI,
    .minus_pi = -PI,
    .series = SERIES,
    .order = OPENRAC_VU0_SINE_HALVES_EE,
};

/* The lane w's: the program takes the fold's ends from $vf0 plus and less pi, whose w is 1. */
static const openrac_vu0_sine_program kSineW = {
    .half_pi = 0x1.921fb6p+0f,
    .pi = 1.0f + PI,
    .minus_pi = 1.0f - PI,
    .series = SERIES,
    .order = OPENRAC_VU0_SINE_HALVES_EE,
};

/* The quaternion program's sqrt(2), at 0xD28 (0x3FB504F3). */
static const float kSqrt2 = 0x1.6a09e6p+0f;

/* What the sum of `angle`'s sine leaves in the accumulator: x + c3 x x^2, its first half, for the folded x. */
static float first_half(const openrac_vu0_sine_program* program, float angle) {
    const float over = openrac_ps2_sub(program->pi, angle), under = openrac_ps2_sub(program->minus_pi, angle);
    const float x = openrac_ee_max(openrac_ee_min(angle, over), under);

    return openrac_ps2_add(x, openrac_ps2_mul(openrac_ps2_mul(x, program->series[0]), openrac_ps2_mul(x, x)));
}

/* $vf15 = the sine of each of its lanes. */
static void sine_lanes(void) {
    float* v = OPENRAC_VU0->vf[15];

    for (int lane = 0; lane < 4; ++lane) {
        OPENRAC_VU0->acc[lane] = first_half(lane == 3 ? &kSineW : &kSine, v[lane]);
    }

    v[0] = openrac_vu0_sine(&kSine, v[0]);
    v[1] = openrac_vu0_sine(&kSine, v[1]);
    v[2] = openrac_vu0_sine(&kSine, v[2]);
    v[3] = openrac_vu0_sine(&kSineW, v[3]);
}

/* 0xC60: the angle in x; its sine in x and its cosine in y. */
void rac4_vu0_sine_cosine(void) {
    float* v = OPENRAC_VU0->vf[15];

    v[1] = openrac_ps2_add(v[0], kSine.half_pi);
    sine_lanes();
}

/* 0xC78: the angle in x; its cosine in x and its sine in y. */
void rac4_vu0_cosine(void) {
    float* v = OPENRAC_VU0->vf[15];

    v[1] = v[0];
    v[0] = openrac_ps2_add(v[0], kSine.half_pi);
    sine_lanes();
}

/* 0xC88: the sine of each lane. */
void rac4_vu0_sine(void) {
    sine_lanes();
}

/* 0xD28: the quaternion in $vf15; the three rows of its rotation in $vf27, $vf28 and $vf29. With
 * p = sqrt(2) q the cross terms are p.y p.z, p.z p.x and p.x p.y less and plus p.x..z p.w, and the
 * diagonal is 1 less two of 2 x^2, 2 y^2 and 2 z^2, in the program's order. */
void rac4_vu0_quaternion_rows(void) {
    float q[4];

    for (int i = 0; i < 4; ++i) {
        q[i] = openrac_ee_number(OPENRAC_VU0->vf[15][i]);
    }

    const float x = q[0] * kSqrt2, y = q[1] * kSqrt2, z = q[2] * kSqrt2, w = q[3] * kSqrt2;
    const float xx = q[0] * q[0] + q[0] * q[0], yy = q[1] * q[1] + q[1] * q[1];
    const float zz = q[2] * q[2] + q[2] * q[2];
    const float yz = y * z, zx = z * x, xy = x * y;
    const float rows[3][4] = {
        {(1.0f - yy) - zz, xy - z * w, zx + y * w, 0.0f},
        {xy + z * w, (1.0f - xx) - zz, yz - x * w, 0.0f},
        {zx - y * w, yz + x * w, (1.0f - xx) - yy, 0.0f},
    };

    memcpy(OPENRAC_VU0->vf[27], rows, sizeof rows);
}

/* 0xDA0: the arc sine of x, in x: pi/2 less sqrt(1 - |x|) times a cubic in |x|, with x's sign. */
void rac4_vu0_arc_sine(void) {
    static const float kHalfPi = 0x1.921b48p+0f; /* 0x3FC90DA4, the cubic's constant term too */
    float* v = OPENRAC_VU0->vf[15];
    const float from = openrac_ee_number(v[0]);
    const float a = openrac_ee_fabs(from);
    const float squared = from * from;
    const float cubic = ((kHalfPi + a * -0x1.b26908p-3f) + squared * 0x1.302c4ep-4f) +
                        squared * (a * -0x1.32dc60p-6f);
    const float turned = cubic * openrac_ee_sqrt(1.0f - a);

    v[3] = 1.0f - a;
    v[0] = (openrac_ee_bits(v[0]) >> 31) != 0 && a != 0.0f ? turned - kHalfPi : kHalfPi - turned;
}

/* VU0's data memory, where the hand-written routines keep registers: $vfN at quadword N. */
#define KEPT(n) G(OPENRAC_VU0_DATA + 16u * (unsigned)(n))

/* Keeps `count` registers from $vf`first`. */
static void keep(int first, int count) {
    memcpy(KEPT(first), OPENRAC_VU0->vf[first], (size_t)count * 16u);
}

/* Takes them back. */
static void restore(int first, int count) {
    memcpy(OPENRAC_VU0->vf[first], KEPT(first), (size_t)count * 16u);
}

/* 0xE10: $vf16 to $vf23. */
void rac4_vu0_keep_temporaries(void) {
    keep(16, 8);
}

/* 0xE90: $vf1 to $vf14. */
void rac4_vu0_keep_low(void) {
    keep(1, 14);
}

/* 0xE50: both. */
void rac4_vu0_keep_all(void) {
    keep(16, 8);
    keep(1, 14);
}

/* 0xF00 and 0xF40 give them back. */
void rac4_vu0_restore_temporaries(void) {
    restore(16, 8);
}

void rac4_vu0_restore_low(void) {
    restore(1, 14);
}
