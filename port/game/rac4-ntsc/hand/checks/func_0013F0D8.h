// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A residual and a prediction whose sums pass both ends of a byte, apart or over each other. */
static void seed_(uint32_t* a) {
    a[0] = kArena + 0x10000 + 16 * rnd(64);
    a[1] = rnd(4) ? kArena + 0x20000 + 16 * rnd(64) : a[0] + 16 * rnd(64);
    a[2] = kArena + 0x30000 + 16 * rnd(64);
    for (uint32_t i = 0; i < 0x300; i += 2) {
        W16(a[1] + i, rnd(8) ? rnd(256) : rnd(0x10000));
        W16(a[2] + i, rnd(8) ? rnd(512) - 256 : rnd(0x10000));
    }
    for (uint32_t i = 0; i < 3; i++) {
        a[i] += rnd(4) ? 0 : rnd(16);
    }
}

#define SEED(a) seed_(a)
