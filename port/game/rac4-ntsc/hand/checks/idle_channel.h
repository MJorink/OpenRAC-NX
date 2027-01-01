// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A channel that is not busy. */
static void idle_channel(uint32_t* a) {
    a[0] = 0x01510000;
    W32(a[0] - 0x3000, (rnd(0x10000) | rnd(0x10000) << 16) & ~0x100);
}

#define SEED(a) idle_channel(a)
