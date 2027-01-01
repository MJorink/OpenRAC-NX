// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* An array anywhere of up to 40 floats, and seeds that are numbers from 1 to 2. */
static void random_floats_seed(uint32_t* a) {
    a[0] = arena(4);
    a[1] = a[0] + 4 * rnd(40);
    a[2] = arena();
    for (int i = 0; i < 4; ++i) {
        W32(a[2] + 4 * i, 0x3F800000u | rnd(0x800000));
    }
}

#define SEED(a) random_floats_seed(a)
