// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_0011A41C: a copy of up to 200 bytes, half of them aligned, some onto the source's own end. */
static void ranges(uint32_t* a) {
    const uint32_t step = rnd(2) ? 16 : 1;
    a[2] = rnd(4) ? rnd(200) : rnd(3);
    a[1] = 0x01810000u + step * rnd(16);
    a[0] = rnd(2) ? a[1] + step * rnd(12) : 0x01820000u + step * rnd(16);
}
#define SEED(a) ranges(a)
