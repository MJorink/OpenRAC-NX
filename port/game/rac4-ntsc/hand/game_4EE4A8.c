/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's points of an interface shape between two frames of its animation (hand-written assembly in the
 * decompilation), in C. In "ps2_float". */
#include "common.h"

#define SHAPE_POINTS 0x70000000u

/* shape_blend_frames: `count` points of x and y from two frames, one behind the other, `t` of the way to the second,
 * scaled and moved by `x` and `y`, into the scratchpad. They are worked out four at a time, so up to three more are. */
void func_004EE4A8(s16 *points, s32 count, s32 x, s32 y, f32 scale_x, f32 scale_y, f32 t) {
    s16 *next = points + count * 2;
    s16 *out = (s16 *)SHAPE_POINTS;
    /* 12 fraction bits. The first frame has what the second leaves, so nothing is lost between them. */
    s32 whole_x = (s32)(scale_x * 4096.0f);
    s32 whole_y = (s32)(scale_y * 4096.0f);
    s16 to_x = (s32)(scale_x * t * 4096.0f);
    s16 to_y = (s32)(scale_y * t * 4096.0f);
    s16 from_x = whole_x - to_x;
    s16 from_y = whole_y - to_y;
    s32 i;

    count = ((u32)(count + 3) >> 2) * 4;
    for (i = 0; i < count * 2; i += 2) {
        out[i] = ((points[i] * from_x + next[i] * to_x) >> 12) + x;
        out[i + 1] = ((points[i + 1] * from_y + next[i + 1] * to_y) >> 12) + y;
    }
}
