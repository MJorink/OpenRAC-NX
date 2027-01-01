/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A sprite shape's points, scaled and moved, in C (hand-written MMI assembly in the original). */
#include "common.h"

/* Scales `count` points (pairs of halfwords) by (scale_x, scale_y) in 12-bit fixed point, moves them by
 * (x, y) and leaves them in the scratchpad, four at a time. In tables/ps2_float.tsv. */
void func_004EE3F0(void *points, s32 count, s32 x, s32 y, f32 scale_x, f32 scale_y) {
    s16 *from = (s16 *)points;
    s16 *to = (s16 *)0x70000000;
    s16 by[2], move[2];
    u32 fours = (u32)(count + 3) >> 2;
    u32 i;
    s32 k;

    by[0] = (s16)(s32)(scale_x * 4096.0f);
    by[1] = (s16)(s32)(scale_y * 4096.0f);
    move[0] = (s16)x;
    move[1] = (s16)y;

    for (i = 0; i < fours; i++) {
        s16 out[8];

        for (k = 0; k < 8; k++) {
            out[k] = (s16)(((from[k] * by[k & 1]) >> 12) + move[k & 1]);
        }
        for (k = 0; k < 8; k++) {
            to[k] = out[k];
        }
        from += 8;
        to += 8;
    }
}
