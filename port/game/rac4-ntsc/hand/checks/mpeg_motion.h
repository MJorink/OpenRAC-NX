// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A block's motion compensation: its record, with a second part or none, and the two sources. */
static void seed_(uint32_t* a) {
    uint32_t stride = 16 * (1 + rnd(4));
    W32(a[0], kArena + 0x10000 + 16 * rnd(64));
    W32(a[0] + 4, rnd(16));
    W32(a[0] + 8, 1 + rnd(16));
    W32(a[0] + 12, rnd(3) ? rnd(9) : 0);
    W32(a[0] + 16, stride);
    uint32_t from = kArena + 0x40000 + 8 * rnd(0x200);  // ld, which the chroma blocks read with, takes no other
    W32(a[0] + 20, from);
    W32(a[0] + 24, from + (rnd(4) ? 16 : 8 * rnd(16)));
}

#define SEED(a) seed_(a)
