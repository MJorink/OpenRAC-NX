/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* One of the core's matrix routines (hand-written VU0 assembly), in C, with its sine and cosine helper
 * func_0013C4A0 done here. In hostgen.json "ps2_float". */
#include "common.h"
#include "vu0.h"

/* The sine series' coefficients, of x^9, x^7, x^5 and x^3. */
extern vu0_f4 D_00167C70;

/* Writes to out the four rows of m, each taken through a turn of angle about x. */
void func_0013C5C0(void *out, void *m, f32 angle) {
    u32 to = (u32)out & ~15u;
    u32 from = (u32)m & ~15u;
    vu0_f4 k = D_00167C70;
    /* The cosine is the series' sine of pi/2 - |angle|; the sine is the root of what is left. */
    f32 x = angle < 0.0f ? 1.570796371e+00f + angle : 1.570796371e+00f - angle;
    f32 x2 = x * x;
    f32 t9 = k.x * x * x2 * x2 * x2 * x2;
    f32 t7 = k.y * x * x2 * x2 * x2;
    f32 t5 = k.z * x * x2 * x2;
    f32 t3 = k.w * x * x2;
    f32 cosine = (0.0f + x) + t3 + t5 + t7 + t9;
    f32 root = 0.0f + __builtin_sqrtf(__builtin_fabsf(1.0f - cosine * cosine));
    f32 sine = angle < 0.0f ? 0.0f - root : 0.0f + root;
    vu0_f4 m0 = {1.0f, 0.0f, 0.0f, 0.0f};
    vu0_f4 m1 = {0.0f, 0.0f, 0.0f, 0.0f};
    vu0_f4 m2 = {0.0f, 0.0f, 0.0f, 0.0f};
    vu0_f4 m3 = {0.0f, 0.0f, 0.0f, 1.0f};
    s32 i;

    cosine = 0.0f + cosine;
    m1.y = 0.0f + cosine;
    m1.z = 0.0f + sine;
    m2.y = 0.0f - sine;
    m2.z = 0.0f + cosine;

    for (i = 0; i < 4; i++) {
        vu0_f4 v = *(vu0_f4 *)(from + i * 16);
        vu0_f4 r;

        r.x = m0.x * v.x + m1.x * v.y + m2.x * v.z + m3.x * v.w;
        r.y = m0.y * v.x + m1.y * v.y + m2.y * v.z + m3.y * v.w;
        r.z = m0.z * v.x + m1.z * v.y + m2.z * v.z + m3.z * v.w;
        r.w = m0.w * v.x + m1.w * v.y + m2.w * v.z + m3.w * v.w;
        *(vu0_f4 *)(to + i * 16) = r;
    }
}
