// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Two equal runs of doublewords, or one that differs somewhere. */
static void same_doubles(uint32_t* a) {
    a[0] = 0x01500000;
    a[1] = 0x01500400;
    a[2] = rnd(8) ? rnd(100) : -rnd(3);
    for (int i = 0; i < 128; i += 4) {
        const uint32_t word = rnd(0x10000) | rnd(0x10000) << 16;
        W32(a[0] + i, word);
        W32(a[1] + i, word ^ (rnd(60) == 0));
    }
}

#define SEED(a) same_doubles(a)
