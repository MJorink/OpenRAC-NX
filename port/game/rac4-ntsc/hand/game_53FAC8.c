/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* How many teams there are, two at least. Its list of them has a room of 24 in it: without teams everybody is
 * one (mp/wide.json). */
s32 func_0053FAC8(void)
{
    u8 bytes[25];
    s32 **p;
    s32 *obj;
    s32 index;
    s32 i;

    if (D_00220DD8 == 0) {
        func_0011A518(bytes, 0, sizeof(bytes));
        p = D_003367B8;
        for (i = 0; i < 10; i++) {
            obj = *p;
            if (obj != 0) {
                index = obj[3013];
                if (index < 25) {
                    if (bytes[index] == 0) {
                        D_00220DD8++;
                        bytes[obj[3013]] = 1;
                    }
                }
            }
            p++;
        }
        if (D_00220DD8 < 2) {
            D_00220DD8 = 2;
        }
    }
    return D_00220DD8;
}
