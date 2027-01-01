// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Up to 200 points from any byte. */
static void shifted_points_seed(uint32_t* a) {
    a[0] = arena(1);
    a[1] = 1 + rnd(200);
}

#define SEED(a) shifted_points_seed(a)
