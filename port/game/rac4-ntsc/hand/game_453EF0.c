/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's test of a point against a camera's view, in C: hand-written VU0 assembly in the decompilation
 * (ASM_FUNC in src/game/00453EF0.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

#define VEC(at) (*(vu0_f4 *)((u32)(at) & ~15u))

/* Whether a point lies inside the view of a camera: its place is at 0x30, the first three rows of the matrix that
 * takes the view volume to -1..1 at 0x40. The coordinates there go to `clip`, unless that is null. */
s32 func_00453EF0(u8 *camera, void *point, void *clip) {
    vu0_f4 eye = VEC(camera + 0x30);
    vu0_f4 p = VEC(point);
    vu0_f4 a = VEC(camera + 0x40);
    vu0_f4 b = VEC(camera + 0x50);
    vu0_f4 c = VEC(camera + 0x60);
    vu0_f4 r;

    p.x = p.x - eye.x;
    p.y = p.y - eye.y;
    p.z = p.z - eye.z;
    r.x = a.x * p.x + b.x * p.y + c.x * p.z;
    r.y = a.y * p.x + b.y * p.y + c.y * p.z;
    r.z = a.z * p.x + b.z * p.y + c.z * p.z;
    r.w = a.w * p.x + b.w * p.y + c.w * p.z;

    /* The routine's bgtz: every address is positive there. The port's game stack, where callers keep `clip`, lies
     * above 0x80000000, so only null means no store. */
    if (clip != 0) {
        VEC(clip) = r;
    }

    return r.x <= 1.0f && r.x >= -1.0f && r.y <= 1.0f && r.y >= -1.0f && r.z <= 1.0f && r.z >= -1.0f;
}
