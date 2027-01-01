// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_L00_006735D8: up to 5 entries naming up to 11 textures, and an address near or far from the limit. */
static void seed_(uint32_t* a) {
    int n = rnd(6), m = rnd(12), k, j;
    W32(0x222DD4, n);
    W32(0x222E1C, m);
    W32(0x222EE0, 0x01810000u + (rnd(0x10000) & 0xFFF0u));
    for (k = 0; k < 8; k++) {
        W32(0x70003000u + 4 * k, rnd(6) ? rnd(200) : 0x7FFFFFFFu);
        W32(0x331700 + 4 * k, rnd(200));
        for (j = 0; j < 16; j++) {
            W8(0x331B00 + 16 * k + j, rnd(5) && j < 15 ? rnd(12) : 255);
        }
    }
    for (k = 0; k < 16; k++) {
        W32(0x330F00 + 4 * k, (rnd(12) << 28) | (next64() & 0x0FFFFFFF));
    }
    a[0] = rnd(4) ? rnd(0x200000) : 0x3FF000u - rnd(0x4000);
}

#define SEED(a) seed_(a)
