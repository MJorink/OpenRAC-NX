/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's matrix of a turn about the x axis, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/game/004FE1B8.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

/* Three rows: a turn about the x axis. */
void func_004FE1B8(f32 (*m)[4], f32 angle) {
    f32 turn[2]; /* the sine and the cosine */
    s32 vf15;
    s32 i;

    for (i = 0; i < 4; i++) {
        m[0][i] = 0.0f;
        m[1][i] = 0.0f;
        m[2][i] = 0.0f;
    }
    vu0_sin_cos(angle, turn, vf15);
    m[0][0] = 1.0f;
    m[1][1] = turn[1];
    m[1][2] = turn[0];
    m[2][1] = -turn[0];
    m[2][2] = turn[1];
}
