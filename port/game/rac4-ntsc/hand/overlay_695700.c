/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's matrix of a turn about the y axis, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/overlays/shared/L00_00695700.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

/* Three rows: a turn about the y axis. */
void func_L00_00695700(f32 (*m)[4], f32 angle) {
    f32 turn[2]; /* the sine and the cosine */
    s32 vf15;
    s32 i;

    for (i = 0; i < 4; i++) {
        m[0][i] = 0.0f;
        m[1][i] = 0.0f;
        m[2][i] = 0.0f;
    }
    vu0_sin_cos(angle, turn, vf15);
    m[0][0] = turn[1];
    m[0][2] = -turn[0];
    m[1][1] = 1.0f;
    m[2][0] = turn[0];
    m[2][2] = turn[1];
}
