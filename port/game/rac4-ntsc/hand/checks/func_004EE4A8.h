// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Two frames of points, on the boundary of a halfword pair, and scales near 1. */
static void seed_(uint32_t* a) {
    a[0] = 0x01810000u + 4 * rnd(16);
    a[1] = 1 + rnd(24);
    for (uint32_t at = 0; at < 0x200; at += 2) {
        W16(a[0] + at, rnd(0x2000) - 0x1000);
    }
    a[4] = fbits(rndf(-3, 3));
    a[5] = fbits(rndf(-3, 3));
    a[6] = fbits(rndf(0, 1));
}
#define SEED(a) seed_(a)
