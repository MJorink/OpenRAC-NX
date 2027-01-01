// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A particle in the middle of its life or at its end; now and then one with no way to go. */
static void swirl(uint32_t* a) {
    const uint32_t p = 0x01500000;
    const int life = 1 + rnd(400);
    a[0] = p;
    for (int i = 0; i < 0x40; i += 4) {
        W32(p + i, rnd(0x10000) | rnd(0x10000) << 16);
    }
    W16(p + 0xA, rnd(6) ? rnd(life) : life - 1);
    for (int i = 0; i < 4; ++i) {
        WF(p + 0x10 + 4 * i, rndf(-100, 100));
    }
    if (rnd(10) == 0) {
        W32(p + 0x28, 0);
        W16(p + 0x2C, 0);
    }
    W16(p + 0x3E, life | rnd(64) << 10);
}

#define SEED(a) swirl(a)
#define RETURNS(at, n, kind) ((kind) == 'f' ? fbits(rndf(-3, 3)) : rnd(0x10000))
