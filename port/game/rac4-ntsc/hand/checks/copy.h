// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A copy between buffers that share an alignment of 2 to 16 bytes, its size of the same or smaller steps. */
static void copy_seed(uint32_t* a) {
    const uint32_t step = 2u << rnd(4);
    a[0] = arena() + step * rnd(3);
    a[1] = arena() + step * rnd(3);
    a[2] = rnd(3) ? 2 + 2 * rnd(60) : 16 * (1 + rnd(8)) + 2 * rnd(8);
}

#define SEED(a) copy_seed(a)
