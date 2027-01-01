// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Up to 40 points, never over what is written. */
static void points_seed(uint32_t* a) {
    a[0] = kArena + 0x2000 + 16 * rnd(256);
    a[1] = kArena + 0x8000 + 8 * rnd(256);
    a[2] = 1 + rnd(40);
}

#define SEED(a) points_seed(a)
