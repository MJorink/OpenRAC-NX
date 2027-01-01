// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_00490AC8: the particle pool (its place, search start, highest used, count and bitmaps) and a slot of it. */
static uint32_t pool_seed() {
    uint32_t base = 0x00300000 + rnd(16) * 0x40;
    W32(0x2214E0, base);
    W32(0x2214E4, rnd(8) == 0 ? 0x7F0 + rnd(32) : rnd(128));
    W32(0x2214E8, rnd(8) == 0 ? (uint32_t)-1 : rnd(8) == 1 ? 0x7F0 + rnd(16) : rnd(128));
    W32(0x2214EC, rnd(100));
    for (int i = 0; i < 0x200; i++) {
        W8(0x2700C0 + i, rnd(3) == 0 ? rnd(256) : rnd(2) ? 0xFF : 0);
    }
    int k = rnd(16);
    for (int i = 0; i < 0x200; i++) {
        if (k == 0) {
            W8(0x2700C0 + i, 0xFF);
        } else if (k == 1) {
            W8(0x2700C0 + i, 0);
        }
    }
    for (int i = 0; i < 0x100; i++) {
        W8(base + i * 0x40, rnd(4));
        W8(base + i * 0x40 + 1, rnd(3) == 0 ? 0x80 | rnd(128) : rnd(128));
    }
    return base;
}

static void slot(uint32_t* a) {
    uint32_t base = pool_seed(), hi = R32(0x2214E8), s;
    s = (hi < 0x800 && rnd(2)) ? hi : rnd(0x100);
    if (rnd(8) == 0) {
        s = 0;
    }
    a[0] = base + s * 0x40;
    if (s == hi && rnd(4) == 0) {
        for (uint32_t i = 0; i < 0x100; i++) {
            W8(0x2700C0 + i, 0);
        }
    }
}

#define SEED(a) slot(a)
