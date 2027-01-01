/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's projection of points to the screen, in C: hand-written VU0 assembly in the decompilation (ASM_FUNC
 * in src/game/004963C8.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

extern u8 D_00229A80[]; /* the camera */

#define VEC(at) (*(vu0_f4 *)((u32)(at) & ~15u))

/* Takes count points (at least one), 16 bytes apart, through the camera's matrix and stores the screen's x and y of
 * each. */
void func_004963C8(void *points, f32 *screen, s32 count) {
    u32 at = (u32)points;
    vu0_f4 a = VEC(D_00229A80 + 0x190);
    vu0_f4 b = VEC(D_00229A80 + 0x1A0);
    vu0_f4 c = VEC(D_00229A80 + 0x1B0);
    vu0_f4 d = VEC(D_00229A80 + 0x1C0);

    do {
        vu0_f4 p = VEC(at);
        f32 x = d.x + a.x * p.x + b.x * p.y + c.x * p.z;
        f32 y = d.y + a.y * p.x + b.y * p.y + c.y * p.z;
        f32 w = d.w + a.w * p.x + b.w * p.y + c.w * p.z;
        f32 scale = 1.0f / w;

        screen[0] = x * scale;
        screen[1] = y * scale;
        at += 16;
        screen += 2;
    } while (--count != 0);
}
