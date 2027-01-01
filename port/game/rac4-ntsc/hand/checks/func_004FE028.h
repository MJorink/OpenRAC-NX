// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A vector (by value: the argument is where it is) about as long as the limit. */
static void limit(uint32_t* a) {
    a[0] = arena();
    for (uint32_t k = 0; k < 4; k++) {
        WF(a[0] + 4 * k, rnd(8) ? rndf(-3, 3) : 0.0f);
    }
    a[1] = fbits(rnd(8) ? rndf(0, 4) : 0.0f);
}
#define SEED(a) limit(a)
