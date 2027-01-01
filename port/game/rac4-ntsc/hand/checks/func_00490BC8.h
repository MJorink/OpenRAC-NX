// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* the particle pool's globals: pool, search start, highest used, count; bitmaps; particles; the update table */
static uint32_t pool_seed() {
    uint32_t base = 0x01810000 + rnd(16) * 0x40;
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
    for (int i = 0; i < 4; i++) {
        W32(0x2706C0 + 4 * i, 0x3B0000 + 16 * i);
    }
    return base;
}

static void live(void) {
    pool_seed();
    W32(0x2214E8, rnd(8) == 0 ? (uint32_t)-1 : rnd(12));
    W32(0x2214E4, rnd(100));
}

#define SEED(a) live()
// The disc keeps its return address in D_002214F8 while it calls out; the C stores 0, and nothing reads it.
#define AFTER_DISC(ram, vf) memset((ram) + 0x002214F8u, 0, 4)
// An update is called with the particle, the next one and the end; $a1 is left as it was, the C gives 0.
#define NOT_SET(at, k) ((k) == 1)
