// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A copy of whole quadwords, one time in three over itself. */
static void quads_seed(uint32_t* a) {
    a[0] = arena();
    a[1] = rnd(3) ? arena() : a[0] + 16 * rnd(6) - 48;
    a[2] = 16 * (1 + rnd(20));
}

#define SEED(a) quads_seed(a)
