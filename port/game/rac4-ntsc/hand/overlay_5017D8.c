/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A moby's movement, or none where its state does not move it or the place two steps on is not one it may go to. The
 * matching C works that place out in one statement of VU0 assembly. In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

extern void func_L01_005011A8(void *);
extern s32 func_0047BA40(vu0_q, s32);

vu0_q func_L01_005017D8(u8 *object) {
    u8 *state;
    s32 index;

    if (object[0x69] != 3 && (object[0x69] != 2 || object[0x20] != 4)) {
        return 0;
    }

    state = *(u8 **)(object + 0xAC);
    func_L01_005011A8(object);
    index = *(s32 *)(state + 0x1D4);

    if (index != -1) {
        vu0_q ahead = vu0_scale_xyz(*(vu0_q *)(state + 0x160), vu0_const_x(0x40000000));

        if (func_0047BA40(vu0_add_xyz(*(vu0_q *)(object + 0x10), ahead), index) == 0) {
            (*(u16 *)(state + 0x1F8))++;
            return 0;
        }
    }

    *(u16 *)(state + 0x1F8) = 0;
    return *(vu0_q *)(state + 0x160);
}
